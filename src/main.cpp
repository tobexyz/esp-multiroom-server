// esp-multiroom-server: a Sendspin server on an ESP32-S3 that takes its audio from the network.
#include <Arduino.h>

#include "audio_out.h"
#include "board.h"
#include "event_log.h"
#include "input_task.h"
#include "players.h"
#include "stream.h"
#include "kit_config.h"
#include "state.h"
#include "web_server.h"
#include "wifi_manager.h"

namespace {

// What the server tells esp-device-kit: its names, its settings and the parts of Wi-Fi that are its own.
const char* const kResetKeys[] = {"settings", nullptr};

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
    hooks.busy = [] { return input_task::active(); };  // while it plays the Wi-Fi does not move to another access point
    kit::begin(config, hooks);
}

}  // namespace

void setup() {
    Serial.begin(115200);
    delay(100);
    Serial.println();
    Serial.println("esp-multiroom-server " FW_VERSION " on " + String(board::current().name()));
    configureKit();  // first: the store needs its namespace
    event_log::begin();
    state::init();
    stream::begin();
    input_task::begin();
    players::begin();
    players::applySettings();
    wifi_manager::begin();
    web_server::begin();
}

void loop() {
    wifi_manager::loop();
    web_server::loop();
    delay(2);
}
