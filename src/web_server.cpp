#include "web_server.h"

#include <esp_heap_caps.h>
#include <esp_system.h>

#include "clients.h"
#include "cpu_load.h"
#include "controller_server.h"
#include "dlna.h"
#include "event_log.h"
#include "input_task.h"
#include "audio_out.h"
#include "board.h"
#include "local_output.h"
#include "players.h"
#include "stream.h"
#include "server_page.h"
#include "state.h"
#include "web_core.h"
#include "web_json.h"
#include "wifi_manager.h"

namespace web_server {

namespace {

using sendspin_device::web::authorized;
using sendspin_device::web::readBody;
using sendspin_device::web::sendError;
using sendspin_device::web::sendJson;
using sendspin_device::web::server;

void handleStatus() {
    if (!authorized()) return;
    mr::Settings s = state::settings();
    sp::Json j = sp::Json::object();
    j.set("fw", sp::Json::string(FW_VERSION));
    j.set("name", sp::Json::string(s.deviceName));
    j.set("uptime", sp::Json::integer(millis() / 1000));
    j.set("heap", sp::Json::integer(ESP.getFreeHeap()));
    j.set("cpu0", sp::Json::integer(cpu_load::percent(0)));
    j.set("cpu1", sp::Json::integer(cpu_load::percent(1)));
    j.set("heapMin", sp::Json::integer((int64_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    j.set("heapBlock", sp::Json::integer((int64_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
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
    input_task::Status in = input_task::status();
    sp::Json input = sp::Json::object();
    input.set("state", sp::Json::string(in.state));
    input.set("error", sp::Json::string(in.error));
    input.set("title", sp::Json::string(in.title));
    input.set("station", sp::Json::string(in.station));
    input.set("format", sp::Json::string(in.format));
    input.set("bytes", sp::Json::integer((int64_t)in.bytes));
    input.set("reconnects", sp::Json::integer(in.reconnects));
    input.set("bufferMs", sp::Json::integer(stream::bufferedMs()));
    input.set("streaming", sp::Json::boolean(stream::running()));
    input.set("chunks", sp::Json::integer((int64_t)stream::chunksSent()));
    input.set("stalls", sp::Json::integer(stream::stalls()));
    j.set("input", input);
    sp::Json list = sp::Json::array();
    {
        // the speaker of this device is the first of the players that can be chosen
        local_output::Status ls0 = local_output::status();
        sp::Json p = sp::Json::object();
        p.set("id", sp::Json::string("local"));
        p.set("name", sp::Json::string("This device (speaker)"));
        p.set("address", sp::Json::string(board::current().name()));
        p.set("found", sp::Json::boolean(audio_out::ready()));
        p.set("selected", sp::Json::boolean(s.localOutput));
        p.set("state", sp::Json::string(s.localOutput && !local_output::startedAtBoot() ? "restart needed" : !audio_out::ready() ? "the DAC is not ready" : ls0.playing ? "in sync" : "ready"));
        p.set("local", sp::Json::boolean(true));
        list.push(p);
    }
    for (const players::Entry& e : players::list()) {
        sp::Json p = sp::Json::object();
        p.set("id", sp::Json::string(e.id));
        p.set("name", sp::Json::string(e.name));
        p.set("address", sp::Json::string(e.address));
        p.set("found", sp::Json::boolean(e.found));
        p.set("selected", sp::Json::boolean(e.selected));
        p.set("delayMs", sp::Json::integer(e.delayMs));
        if (e.hasLink) {
            p.set("state", sp::Json::string(e.link.state));
            p.set("error", sp::Json::string(e.link.error));
            p.set("streaming", sp::Json::boolean(e.link.streaming));
            p.set("volume", sp::Json::integer(e.link.volume));
            p.set("muted", sp::Json::integer(e.link.muted));
            p.set("supportsVolume", sp::Json::boolean(e.link.supportsVolume));
            p.set("supportsMute", sp::Json::boolean(e.link.supportsMute));
            p.set("connected", sp::Json::boolean(e.link.connected));
            p.set("chunks", sp::Json::integer(e.link.chunks));
            p.set("late", sp::Json::integer(e.link.late));
            p.set("dropped", sp::Json::integer(e.link.dropped));
            p.set("refused", sp::Json::integer(e.link.refused));
            p.set("codec", sp::Json::string(e.link.codec));
            p.set("player", sp::Json::boolean(e.link.player));
            p.set("visualizer", sp::Json::boolean(e.link.visualizer));
            p.set("vizFrames", sp::Json::integer(e.link.vizFrames));
            p.set("vizDropped", sp::Json::integer(e.link.vizDropped));
        }
        list.push(p);
    }
    j.set("players", list);
    j.set("controllers", sp::Json::integer(controller_server::connected()));
    {
        dlna::Status d = dlna::status();
        sp::Json o = sp::Json::object();
        o.set("enabled", sp::Json::boolean(d.enabled));
        o.set("announced", sp::Json::boolean(d.announced));
        o.set("state", sp::Json::string(d.state));
        o.set("title", sp::Json::string(d.title));
        o.set("uri", sp::Json::string(d.uri));
        o.set("error", sp::Json::string(d.error));
        o.set("subscribers", sp::Json::integer(d.subscribers));
        o.set("actions", sp::Json::integer(d.actions));
        j.set("dlna", o);
    }
    sp::Json au = sp::Json::object();
    au.set("board", sp::Json::string(board::current().name()));
    au.set("ready", sp::Json::boolean(audio_out::ready()));
    au.set("error", sp::Json::string(audio_out::error().c_str()));
    au.set("rate", sp::Json::integer(audio_out::sampleRate()));
    au.set("enabled", sp::Json::boolean(local_output::enabled()));
    au.set("output", sp::Json::string(s.output));
    au.set("volume", sp::Json::integer(s.volume));
    au.set("muted", sp::Json::boolean(s.muted));
    au.set("diag", sp::Json::string(audio_out::diagnostics().c_str()));
    local_output::Status ls = local_output::status();
    au.set("playing", sp::Json::boolean(ls.playing));
    au.set("queuedMs", sp::Json::integer(ls.queuedMs));
    au.set("errorUs", sp::Json::integer(ls.errorUs));
    au.set("softInserted", sp::Json::integer(ls.softInserted));
    au.set("softDropped", sp::Json::integer(ls.softDropped));
    au.set("resyncs", sp::Json::integer(ls.resyncs));
    au.set("underruns", sp::Json::integer(ls.underruns));
    au.set("lateDropped", sp::Json::integer((int64_t)ls.lateDropped));
    j.set("audio", au);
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
    players::applySettings();  // the chosen players may have changed
    local_output::applySettings();  // and the delay behind the DAC
    sendJson(200, j);
}

void handleTone() {
    if (!authorized()) return;
    sp::Json body;
    if (!readBody(body) || !body.isObject()) return sendError(400, "the body is not a JSON object");
    const sp::Json* ch = body.get("channel");
    std::string c = ch != nullptr && ch->isString() ? ch->asString() : "both";
    if (c != "left" && c != "right" && c != "both") return sendError(400, "channel must be left, right or both");
    if (!audio_out::ready()) return sendError(503, "the DAC is not ready");
    audio_out::playTone(c == "left" ? 1 : c == "right" ? 2 : 3);
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

void handlePlay() {
    if (!authorized()) return;
    if (state::settings().inputUrl.empty()) return sendError(400, "set the address of the stream first");
    input_task::play();
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

void handleStop() {
    if (!authorized()) return;
    input_task::stop();
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

void handlePairingList() {
    if (!authorized()) return;
    sp::Json j = sp::Json::object();
    sp::Json list = sp::Json::array();
    for (const clients::Info& i : clients::live()) {
        sp::Json o = sp::Json::object();
        o.set("source", sp::Json::string(i.source));
        o.set("id", sp::Json::string(i.clientId));
        o.set("name", sp::Json::string(i.name));
        o.set("product", sp::Json::string(i.product));
        o.set("state", sp::Json::string(i.state));
        o.set("hold", sp::Json::string(i.hold));
        o.set("paired", sp::Json::boolean(i.paired));
        o.set("token", sp::Json::boolean(i.tokenKnown));
        o.set("offersCode", sp::Json::boolean(i.offersCode));
        o.set("codeState", sp::Json::string(i.codeState));
        o.set("deviceMessage", sp::Json::string(i.deviceMessage));
        list.push(o);
    }
    j.set("clients", list);
    sp::Json recs = sp::Json::array();
    for (const clients::Record& r : clients::records()) {
        sp::Json o = sp::Json::object();
        o.set("id", sp::Json::string(r.id));
        o.set("name", sp::Json::string(r.name));
        recs.push(o);
    }
    j.set("records", recs);
    sendJson(200, j);
}

void handlePairingToken() {
    if (!authorized()) return;
    sp::Json body;
    if (!readBody(body) || !body.isObject()) return sendError(400, "the body is not a JSON object");
    const sp::Json* t = body.get("token");
    if (t == nullptr || !t->isString()) return sendError(400, "no token");
    std::string clientId, error;
    if (!clients::setToken(t->asString(), clientId, error)) return sendError(400, error.c_str());
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    j.set("id", sp::Json::string(clientId));
    sendJson(200, j);
}

void handlePairingClient(bool unpair) {
    if (!authorized()) return;
    sp::Json body;
    if (!readBody(body) || !body.isObject()) return sendError(400, "the body is not a JSON object");
    const sp::Json* id = body.get("id");
    if (id == nullptr || !id->isString() || id->asString().size() != 43) return sendError(400, "no client");
    if (unpair) clients::unpair(id->asString());
    else clients::approve(id->asString());
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

// Pairing with the static code: {id} starts it (the device then waits for the gesture of its operator), {id, code} types the code of the device.
void handlePairingCode() {
    if (!authorized()) return;
    sp::Json body;
    if (!readBody(body) || !body.isObject()) return sendError(400, "the body is not a JSON object");
    const sp::Json* id = body.get("id");
    if (id == nullptr || !id->isString() || id->asString().size() != 43) return sendError(400, "no client");
    const sp::Json* code = body.get("code");
    if (code == nullptr) {
        if (!clients::startCode(id->asString())) return sendError(409, "this client does not offer the pairing code or is not connected");
    } else {
        if (!code->isString() || !clients::enterCode(id->asString(), code->asString())) return sendError(400, "the code is 8 digits");
    }
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

void handlePairingApprove() { handlePairingClient(false); }
void handlePairingUnpair() { handlePairingClient(true); }

// The volume, the mute and the output delay of one player: {id, volume?, muted?, delayMs?} (delayMs null: back to the player's own value).
void handlePlayer() {
    if (!authorized()) return;
    sp::Json body;
    if (!readBody(body) || !body.isObject()) return sendError(400, "the body is not a JSON object");
    const sp::Json* id = body.get("id");
    if (id == nullptr || !id->isString() || id->asString().empty()) return sendError(400, "no player");
    const sp::Json* volume = body.get("volume");
    const sp::Json* muted = body.get("muted");
    const sp::Json* delay = body.get("delayMs");
    if (volume != nullptr && (!volume->isInt() || !players::setPlayerVolume(id->asString(), (int)volume->asInt()))) return sendError(409, "the player does not take a volume now");
    if (muted != nullptr && (!muted->isBool() || !players::setPlayerMute(id->asString(), muted->asBool()))) return sendError(409, "the player does not take a mute now");
    if (body.has("delayMs")) {
        sp::Json map = sp::Json::object();
        for (const auto& d : state::settings().playerDelays) {
            if (d.first != id->asString()) map.set(d.first, sp::Json::integer(d.second));
        }
        if (delay != nullptr && !delay->isNull()) {
            if (!delay->isInt()) return sendError(400, "the delay must be a number of milliseconds");
            map.set(id->asString(), *delay);
        }
        sp::Json patch = sp::Json::object();
        patch.set("playerDelays", map);
        std::string error;
        if (!state::changeSettings(patch, &error)) return sendError(400, error.c_str());
        players::applySettings();  // the link takes the new delay
    }
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

void handleScan() {
    if (!authorized()) return;
    players::rescan();
    sp::Json j = sp::Json::object();
    j.set("ok", sp::Json::boolean(true));
    sendJson(200, j);
}

}  // namespace

void begin() {
    web_core::begin(kServerPage);
    dlna::begin();  // its routes and headers must be in place before the server starts
    server().on("/api/status", HTTP_GET, handleStatus);
    server().on("/api/settings", HTTP_GET, handleSettingsGet);
    server().on("/api/settings", HTTP_POST, handleSettingsPost);
    server().on("/api/tone", HTTP_POST, handleTone);
    server().on("/api/play", HTTP_POST, handlePlay);
    server().on("/api/stop", HTTP_POST, handleStop);
    server().on("/api/players/scan", HTTP_POST, handleScan);
    server().on("/api/player", HTTP_POST, handlePlayer);
    server().on("/api/pairing", HTTP_GET, handlePairingList);
    server().on("/api/pairing/token", HTTP_POST, handlePairingToken);
    server().on("/api/pairing/approve", HTTP_POST, handlePairingApprove);
    server().on("/api/pairing/code", HTTP_POST, handlePairingCode);
    server().on("/api/pairing/unpair", HTTP_POST, handlePairingUnpair);
    web_core::start();
}

void loop() { web_core::loop(); }

}  // namespace web_server
