// esp-multiroom-server: a Sendspin server on an ESP32-S3 that takes its audio from the network.
#include <Arduino.h>
#include <ESPmDNS.h>

#include "audio_out.h"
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

// Arduino lets malloc() put only blocks of more than 4096 bytes in the PSRAM; the buffers of the stream (a chunk of 20 ms is 3840 bytes, the FLAC encoder has three of them for each
// player, then a copy, the samples and the frame) are just below that and took 25 to 40 KB of the scarce internal memory, which an https connection to the radio and the web
// server then lacked (the board showed 17 KB free). From this size on, blocks go to the PSRAM (the internal memory is used when that is full). MR_BULK_LIMIT is in platformio.ini.
extern "C" void heap_caps_malloc_extmem_enable(size_t limit);
#ifndef MR_BULK_LIMIT
#define MR_BULK_LIMIT 1024
#endif

void setup() {
    heap_caps_malloc_extmem_enable(MR_BULK_LIMIT);
    Serial.begin(115200);
    delay(100);
    Serial.println();
    Serial.println("esp-multiroom-server " FW_VERSION " on " + String(board::current().name()));
    configureKit();  // first: the store needs its namespace
    event_log::begin();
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
    wifi_manager::loop();
    web_server::loop();
    audio_out::loop();  // a change of the volume, the mute or the output (web page, controller, group volume) reaches the DAC here
    delay(2);
}
