#include "cpu_load.h"

#include <Arduino.h>
#include <esp_freertos_hooks.h>
#include <esp_timer.h>

#include "event_log.h"

namespace cpu_load {

namespace {
volatile uint64_t gIdleUs[2] = {0, 0};
volatile uint64_t gLastCall[2] = {0, 0};
uint64_t gWindowStart = 0;
uint64_t gIdleAtStart[2] = {0, 0};
volatile int gPercent[2] = {-1, -1};
uint32_t gLastLogged = 0;

/// The idle task calls this over and over while it runs; gaps of more than a millisecond between two calls are time that something else had the core.
bool idle(int core) {
    uint64_t now = (uint64_t)esp_timer_get_time();
    uint64_t last = gLastCall[core];
    if (last != 0 && now - last < 1000) gIdleUs[core] += now - last;
    gLastCall[core] = now;
    return true;
}
bool idle0() { return idle(0); }
bool idle1() { return idle(1); }
}  // namespace

void begin() {
    esp_register_freertos_idle_hook_for_cpu(idle0, 0);
    esp_register_freertos_idle_hook_for_cpu(idle1, 1);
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
    uint32_t ms = millis();
    if ((gPercent[0] >= 85 || gPercent[1] >= 85) && ms - gLastLogged > 9000) {
        gLastLogged = ms;
        event_log::add("cpu: core 0 %d%%, core 1 %d%%", gPercent[0], gPercent[1]);
    }
}

}  // namespace cpu_load
