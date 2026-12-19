#include "web_server.h"

#include <esp_system.h>

#include "event_log.h"
#include "server_page.h"
#include "state.h"
#include "web_core.h"
#include "wifi_manager.h"

namespace web_server {

namespace {

using web_core::authorized;
using web_core::readBody;
using web_core::sendError;
using web_core::sendJson;
using web_core::server;

void handleStatus() {
    if (!authorized()) return;
    mr::Settings s = state::settings();
    sp::Json j = sp::Json::object();
    j.set("fw", sp::Json::string(FW_VERSION));
    j.set("name", sp::Json::string(s.deviceName));
    j.set("uptime", sp::Json::integer(millis() / 1000));
    j.set("heap", sp::Json::integer(ESP.getFreeHeap()));
    j.set("psram", sp::Json::integer(ESP.getFreePsram()));
    sp::Json w = sp::Json::object();
    w.set("ssid", sp::Json::string(wifi_manager::ssid().c_str()));
    w.set("ap", sp::Json::string(wifi_manager::accessPointActive() ? wifi_manager::accessPointName().c_str() : ""));
    w.set("ip", sp::Json::string(wifi_manager::ip().c_str()));
    w.set("rssi", sp::Json::integer(wifi_manager::rssi()));
    w.set("host", sp::Json::string(wifi_manager::hostname().c_str()));
    w.set("bssid", sp::Json::string(wifi_manager::bssid().c_str()));
    w.set("mac", sp::Json::string(wifi_manager::mac().c_str()));
    j.set("wifi", w);
    sp::Json log = sp::Json::array();
    for (const std::string& line : event_log::lines()) log.push(sp::Json::string(line));
    j.set("log", log);
    sendJson(200, j);
}

void handleSettingsGet() {
    if (!authorized()) return;
    sendJson(200, state::settings().toJson(false));
}

void handleSettingsPost() {
    if (!authorized()) return;
    sp::Json patch;
    if (!readBody(patch)) return sendError(400, "the body is not a JSON object");
    std::string before = state::settings().deviceName;
    std::string err;
    if (!state::changeSettings(patch, &err)) return sendError(400, err.c_str());
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    mr::Settings now = state::settings();
    j.set("settings", now.toJson(false));
    j.set("needsRestart", sp::Json::boolean(before != now.deviceName));
    sendJson(200, j);
}

}  // namespace

void begin() {
    web_core::begin(kServerPage);
    server().on("/api/status", HTTP_GET, handleStatus);
    server().on("/api/settings", HTTP_GET, handleSettingsGet);
    server().on("/api/settings", HTTP_POST, handleSettingsPost);
    web_core::start();
}

void loop() { web_core::loop(); }

}  // namespace web_server
