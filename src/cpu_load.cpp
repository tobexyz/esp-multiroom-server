#include "cpu_load.h"

#include <Arduino.h>
#include <esp_freertos_hooks.h>
#include <esp_timer.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "cpu_profile.h"
#include "event_log.h"

namespace cpu_load {

namespace {
volatile uint64_t gIdleUs[2] = {0, 0};
volatile uint64_t gLastCall[2] = {0, 0};
uint64_t gWindowStart = 0;
uint64_t gIdleAtStart[2] = {0, 0};
volatile int gPercent[2] = {-1, -1};
uint32_t gLastLogged = 0;

mr::CpuProfile gProfile[2];

/// The idle task calls this over and over while it runs. The hook answers false, which makes the idle task call it again at once instead of sleeping until the next tick (an answer of true gives
/// one call per tick, and the gaps would then look like work). A gap of more than 100 us between two calls is time that something else had the core.
bool idle(int core) {
    uint64_t now = (uint64_t)esp_timer_get_time();
    uint64_t last = gLastCall[core];
    if (last != 0 && now - last < 100) gIdleUs[core] += now - last;
    gLastCall[core] = now;
    return false;
}
bool idle0() { return idle(0); }
bool idle1() { return idle(1); }

// The functions of FreeRTOS that name the task that runs on a core are called differently in the versions of ESP-IDF: both are declared weak, the one that exists is used.
extern "C" {
TaskHandle_t xTaskGetCurrentTaskHandleForCPU(BaseType_t core) __attribute__((weak));
TaskHandle_t xTaskGetCurrentTaskHandleForCore(BaseType_t core) __attribute__((weak));
}

TaskHandle_t runningOn(int core) {
    if (xTaskGetCurrentTaskHandleForCore != nullptr) return xTaskGetCurrentTaskHandleForCore(core);
    if (xTaskGetCurrentTaskHandleForCPU != nullptr) return xTaskGetCurrentTaskHandleForCPU(core);
    return nullptr;
}

/// A task on one core that, every few milliseconds, notes which task runs on the other core (so it never notes itself). It runs as a task: an interrupt hook would be called while the flash is
/// written, with the cache off, and crashed the start (the board did not boot with such a hook).
void sampler(void* arg) {
    int target = (int)(intptr_t)arg;
    static const uint8_t kDelays[] = {2, 3, 1, 3, 2, 1, 3};  // not a fixed step: a fixed one could follow the rhythm of a task that wakes every few ticks
    for (unsigned i = 0;; i++) {
        TaskHandle_t t = runningOn(target);
        if (t != nullptr) gProfile[target].sample(t, pcTaskGetName(t));
        vTaskDelay(kDelays[i % sizeof(kDelays)]);
    }
}
}  // namespace

void begin() {
    esp_register_freertos_idle_hook_for_cpu(idle0, 0);
    esp_register_freertos_idle_hook_for_cpu(idle1, 1);
    xTaskCreatePinnedToCore(sampler, "cpuprof0", 2048, (void*)0, 20, nullptr, 1);  // notes core 0 from core 1
    xTaskCreatePinnedToCore(sampler, "cpuprof1", 2048, (void*)1, 20, nullptr, 0);  // notes core 1 from core 0
    gWindowStart = (uint64_t)esp_timer_get_time();
}

int percent(int core) { return core == 0 || core == 1 ? gPercent[core] : -1; }

void update() {
    uint64_t now = (uint64_t)esp_timer_get_time();
    if (now - gWindowStart < 5000000) return;
    uint64_t span = now - gWindowStart;
    for (int core = 0; core < 2; core++) {
        uint64_t idleUs = gIdleUs[core];
        uint64_t idle = idleUs - gIdleAtStart[core];
        gIdleAtStart[core] = idleUs;
        int load = 100 - (int)(idle * 100 / span);
        gPercent[core] = load < 0 ? 0 : load > 100 ? 100 : load;
    }
    gWindowStart = now;
    char who0[80], who1[80];
    gProfile[0].takeTop(who0, sizeof(who0), 4, 3);
    gProfile[1].takeTop(who1, sizeof(who1), 4, 3);
    uint32_t ms = millis();
    if ((gPercent[0] >= 70 || gPercent[1] >= 70) && ms - gLastLogged > 9000) {
        gLastLogged = ms;
        event_log::add("cpu: core 0 %d%%: %s", gPercent[0], who0);  // two lines: one line would be cut at 120 characters
        event_log::add("cpu: core 1 %d%%: %s", gPercent[1], who1);
    }
}

}  // namespace cpu_load
