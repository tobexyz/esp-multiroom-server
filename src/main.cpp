// esp-multiroom-server: a Sendspin server on an ESP32-S3 that takes its audio from the network.
#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_timer.h>

#include "audio_out.h"
#include "cpu_load.h"
#include "controller_server.h"
#include "board.h"
#include "clients.h"
#include "event_log.h"
#include "input_task.h"
#include "local_output.h"
#include "players.h"
#include "settings.h"
#include "stream.h"
#include "kit_config.h"
#include "state.h"
#include "web_server.h"
#include "wifi_manager.h"

namespace {

// What the server tells esp-device-kit: its names, its settings and the parts of Wi-Fi that are its own.
// the settings, the pairings of the clients and the stations of internet radio (their number and one key each, see state.cpp)
const char* const kResetKeys[] = {"settings", "srvrec", "srvappr", "srvpin", "stn", "st0", "st1", "st2", "st3", "st4", "st5", "st6", "st7", "st8", "st9",
                                  "st10", "st11", "st12", "st13", "st14", "st15", "st16", "st17", "st18", "st19", nullptr};

void configureKit() {
    kit::Config config;
    config.productName = "ESP Multiroom Server";
    config.defaultHostName = "esp-multiroom-server";
    config.accessPointPrefix = "Multiroom";
    config.storeNamespace = "multiroom";
    config.resetKeys = kResetKeys;
    kit::Hooks hooks;
    hooks.deviceName = [] { return state::settings().deviceName; };
    hooks.webPassword = [] { return state::settings().webPassword; };
    hooks.resetSettings = [] { state::resetSettings(); };
    hooks.onMdnsStarted = [] {
        // the Sendspin controllers (YAACC, Music Assistant and others) find this server by this service
        if (state::settings().controller) {
            MDNS.addService("sendspin-server", "tcp", controller_server::kPort);
            MDNS.addServiceTxt("sendspin-server", "tcp", "path", controller_server::kPath);
            MDNS.addServiceTxt("sendspin-server", "tcp", "name", state::settings().deviceName.c_str());
            // this server takes the controller of a phone beside the player it dials on the same phone (two connections of one client id, none replaces the other): YAACC then keeps its
            // controller (the card with the link button and the volume) while the phone plays from this server
            MDNS.addServiceTxt("sendspin-server", "tcp", "parallel", "1");
        }
    };
    hooks.onNetworkReady = [] {
        controller_server::start();
        // after a restart the input plays again if the user wants it (once: a stop stays a stop)
        static bool autoplayed = false;
        if (mr::shouldAutoplay(state::settings(), !wifi_manager::accessPointActive(), autoplayed)) {
            autoplayed = true;
            event_log::add("autoplay: %s", state::settings().inputUrl.c_str());
            input_task::play();
        }
    };
    hooks.busy = [] { return input_task::active(); };  // while it plays the Wi-Fi does not move to another access point
    kit::begin(config, hooks);
}

}  // namespace

// A failed allocation ends in abort() ("CRASH (exception or abort)" after the restart) without a word about the size: this logs it first (the line is kept over the restart, see the
// log lines that begin with "was:"). The versions that must not abort (std::nothrow) return null.
#include <cstdlib>
#include <new>
#include <esp_heap_caps.h>
static void* checkedNew(size_t n) {
    void* p = malloc(n ? n : 1);
    if (p == nullptr) {
        event_log::add("OUT OF MEMORY: new %u bytes; heap %uK blk %uK", (unsigned)n, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                       (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
        delay(50);  // the serial port gets the line out
        abort();
    }
    return p;
}
void* operator new(size_t n) { return checkedNew(n); }
void* operator new[](size_t n) { return checkedNew(n); }
void* operator new(size_t n, const std::nothrow_t&) noexcept { return malloc(n ? n : 1); }
void* operator new[](size_t n, const std::nothrow_t&) noexcept { return malloc(n ? n : 1); }

// Arduino lets malloc() put only blocks of more than 4096 bytes in the PSRAM. A global limit of 1024 (MR_BULK_LIMIT=1024) freed 40 KB of the internal memory but made the board slower
// at everything (the MP3 decoder ran at 0.6 times real time instead of 4 times, the web page hung, the task watchdog reset it: very likely the packets of the Wi-Fi and TCP, 1.5 KB each,
// went to the PSRAM too), so the default stays 4096 and the big buffers that are known (the buffers of the stream to a player, PlayerFeed::kBulkBytes) are made a little bigger than 4096.
extern "C" void heap_caps_malloc_extmem_enable(size_t limit);
#ifndef MR_BULK_LIMIT
#define MR_BULK_LIMIT 4096
#endif

void setup() {
    heap_caps_malloc_extmem_enable(MR_BULK_LIMIT);
    Serial.begin(115200);
    delay(100);
    Serial.println();
    Serial.println("esp-multiroom-server " FW_VERSION " on " + String(board::current().name()));
    configureKit();  // first: the store needs its namespace
    event_log::begin();
    cpu_load::begin();
    // the Wi-Fi of this device: when it drops or moves, the players and the source of the stream stall at the same moment (the reason numbers are those of esp_wifi_types.h: 2 auth
    // expire, 4 assoc expire, 8 assoc leave, 15 4-way handshake timeout, 200 beacon timeout, 201 no AP found, 202 auth fail, 205 connection fail)
    WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
        if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) event_log::add("wifi: disconnected, reason %d, rssi %d", (int)info.wifi_sta_disconnected.reason, (int)info.wifi_sta_disconnected.rssi);
        else if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) event_log::add("wifi: connected, channel %d", (int)info.wifi_sta_connected.channel);
        else if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) event_log::add("wifi: got the address");
    });
    state::init();
    clients::begin();
    stream::begin();
    local_output::begin();  // the DAC of the board: a member of the group
    input_task::begin();
    players::begin();
    players::applySettings();
    wifi_manager::begin();
    web_server::begin();
}

void loop() {
    // the task that serves the web page has the lowest priority of the busy ones: when the others take all of the core, it waits. The longest wait is logged (every 10 s, only when it is long).
    static uint64_t lastRun = 0, windowStart = 0, longest = 0;
    uint64_t now = esp_timer_get_time();
    if (lastRun != 0 && now - lastRun > longest) longest = now - lastRun;
    lastRun = now;
    if (now - windowStart >= 10000000) {
        if (longest > 300000) event_log::add("web loop: waited up to %u ms for the CPU in 10 s", (unsigned)(longest / 1000));
        windowStart = now;
        longest = 0;
    }
    cpu_load::update();
    // the lowest free internal memory since the start: said when it falls below 24 KB and again each time it is a third lower, so that the lines before it in the log say what happened
    static uint32_t lowLogged = 24 * 1024;
    uint32_t lowest = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    if (lowest < lowLogged - lowLogged / 3) {
        lowLogged = lowest;
        event_log::add("heap: the lowest free internal memory so far is %u bytes (now %uK, largest block %uK)", (unsigned)lowest, (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
                       (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    }
    // the stack that each long-lived task has never used, once after the start and then every 10 minutes: what is not used can be taken away from the scarce internal memory
    static uint32_t nextStackReport = 100000;
    if (millis() > nextStackReport) {
        nextStackReport = millis() + 600000;
        static const char* const kTasks[] = {"loopTask", "stream", "viz", "players", "dlna", "controller", "input", "link", "audio", "cpuprof0"};
        char line[112];
        int n = snprintf(line, sizeof(line), "stacks never used (bytes):");
        for (const char* name : kTasks) {
            TaskHandle_t t = xTaskGetHandle(name);
            if (t == nullptr) continue;
            char part[28];
            int w = snprintf(part, sizeof(part), " %s %u", name, (unsigned)uxTaskGetStackHighWaterMark(t));
            if (n + w >= (int)sizeof(line) - 1) {
                event_log::add("%s", line);
                n = snprintf(line, sizeof(line), "stacks:");
            }
            n += snprintf(line + n, sizeof(line) - (size_t)n, "%s", part);
        }
        event_log::add("%s", line);
    }
    wifi_manager::loop();
    web_server::loop();
    audio_out::loop();  // a change of the volume, the mute or the output (web page, controller, group volume) reaches the DAC here
    delay(2);
}
