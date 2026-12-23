#include "dlna.h"

#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_system.h>

#include <vector>

#include "event_log.h"
#include "group.h"
#include "input_task.h"
#include "kit_guard.h"
#include "renderer_control.h"
#include "soap.h"
#include "ssdp.h"
#include "state.h"
#include "identity.h"
#include "store.h"
#include "upnp_desc.h"
#include "upnp_events.h"
#include "web_core.h"
#include "wifi_manager.h"

namespace dlna {

namespace {

SemaphoreHandle_t gMutex = nullptr;  // the transport and the subscriptions
std::string gUuid;                   // "uuid:...."
mr::Subscriptions gSubs;
uint32_t gActions = 0;
bool gAnnounced = false;

/// What the transport asks of the input of the server.
class InputOutput : public mr::Transport::Output {
public:
    bool play(const std::string& url, const std::string& title) override {
        input_task::playUrl(url, title);
        return true;
    }
    void pause() override { input_task::pause(); }
    bool resume() override { return input_task::resume(); }
    void stop() override { input_task::stop(); }
};

/// The volume and the mute are those of the group, as a Sendspin controller sets them.
class GroupBackend : public mr::RendererControl::Backend {
public:
    int volume() override { return group::controllerState().volume; }
    void setVolume(int percent) override {
        sp::ControllerCommand c;
        c.command = "volume";
        c.volume = percent;
        group::handleCommand(c);
    }
    bool muted() override { return group::controllerState().muted; }
    void setMuted(bool muted) override {
        sp::ControllerCommand c;
        c.command = "mute";
        c.mute = muted ? 1 : 0;
        group::handleCommand(c);
    }
    int positionSeconds() override { return input_task::positionSeconds(); }
};

InputOutput gOutput;
GroupBackend gBackend;
mr::Transport gTransport(gOutput);
mr::RendererControl gControl(gTransport, gBackend);

bool enabled() { return state::settings().dlna; }

std::string serverString() { return std::string("ESP32/1.0 UPnP/1.0 esp-multiroom-server/") + FW_VERSION; }
std::string location() { return std::string("http://") + WiFi.localIP().toString().c_str() + "/upnp/desc.xml"; }

struct ServiceInfo {
    const char* name;
    const char* type;
};
const ServiceInfo kServices[] = {{"AVTransport", mr::kAvTransportType}, {"RenderingControl", mr::kRenderingControlType}, {"ConnectionManager", mr::kConnectionManagerType}};

// ---------------------------------------------------------------- HTTP

void sendXml(int code, const std::string& body) { web_core::server().send(code, "text/xml; charset=\"utf-8\"", body.c_str()); }

void handleDescription() {
    if (!enabled()) return web_core::server().send(503, "text/plain", "off");
    sendXml(200, mr::deviceDescription(state::settings().deviceName, gUuid, FW_VERSION));
}

void handleScpd(const char* service) {
    if (!enabled()) return web_core::server().send(503, "text/plain", "off");
    sendXml(200, mr::scpd(service));
}

void handleControl(const ServiceInfo& info) {
    WebServer& server = web_core::server();
    if (!enabled()) return server.send(503, "text/plain", "off");
    mr::SoapRequest request;
    std::string error;
    String body = server.arg("plain");
    if (!mr::parseSoap(server.header("SOAPACTION").c_str(), body.c_str(), request, error) || request.service != info.type) {
        return sendXml(500, mr::soapFault(401, "Invalid Action"));
    }
    mr::RendererControl::Result r;
    {
        kit::Guard g(gMutex);
        r = gControl.call(request.service, request.action, request.args);
        gActions++;
    }
    if (!mr::quietDlnaAction(request.action, r.ok)) event_log::add("dlna: %s%s", request.action.c_str(), r.ok ? "" : (" -> " + std::to_string(r.code)).c_str());
    if (r.ok) sendXml(200, mr::soapResponse(request.service, request.action, r.out));
    else sendXml(500, mr::soapFault(r.code, r.text));
}

void handleSubscribe(const ServiceInfo& info) {
    WebServer& server = web_core::server();
    if (!enabled()) return server.send(503, "text/plain", "off");
    String sid = server.header("SID");
    int timeout = mr::parseTimeout(server.header("TIMEOUT").c_str());
    std::string newSid;
    {
        kit::Guard g(gMutex);
        int64_t now = (int64_t)(millis() / 1000);
        if (sid.length() > 0) {
            if (!gSubs.renew(sid.c_str(), timeout, now)) return server.send(412, "text/plain", "unknown SID");
            newSid = sid.c_str();
        } else {
            mr::Callback cb;
            if (server.header("NT") != "upnp:event" || !mr::parseCallback(server.header("CALLBACK").c_str(), cb)) return server.send(412, "text/plain", "bad NT or CALLBACK");
            newSid = gSubs.add(info.name, cb, timeout, now);
        }
    }
    server.sendHeader("SID", newSid.c_str());
    server.sendHeader("TIMEOUT", String("Second-") + timeout);
    server.sendHeader("Server", serverString().c_str());
    server.send(200, "text/plain", "");  // the first event follows from the task (the SID is known to the control point by then)
}

void handleUnsubscribe() {
    WebServer& server = web_core::server();
    String sid = server.header("SID");
    kit::Guard g(gMutex);
    server.send(gSubs.remove(sid.c_str()) ? 200 : 412, "text/plain", "");
}

// ---------------------------------------------------------------- the events

/// The body of the event of a service, with the state as it is now (call with the lock held).
std::string eventBody(const std::string& service) {
    if (service == "AVTransport") return mr::propertySet({{"LastChange", mr::avtLastChange(gTransport.avtState())}});
    if (service == "RenderingControl") {
        sp::ControllerState s = group::controllerState();
        return mr::propertySet({{"LastChange", mr::rcsLastChange(s.volume, s.muted)}});
    }
    return mr::propertySet({{"SourceProtocolInfo", ""}, {"SinkProtocolInfo", mr::sinkProtocolInfo()}, {"CurrentConnectionIDs", "0"}});
}

/// One NOTIFY. @return true if the control point answered with a 2xx
bool sendNotify(const mr::Callback& cb, const std::string& sid, uint32_t seq, const std::string& body) {
    WiFiClient client;
    client.setTimeout(1);
    if (!client.connect(cb.host.c_str(), (uint16_t)cb.port, 1500)) return false;
    std::string head = "NOTIFY " + cb.path + " HTTP/1.1\r\nHOST: " + cb.host + ":" + std::to_string(cb.port) + "\r\nCONTENT-TYPE: text/xml; charset=\"utf-8\"\r\nNT: upnp:event\r\nNTS: upnp:propchange\r\nSID: " +
                       sid + "\r\nSEQ: " + std::to_string(seq) + "\r\nCONTENT-LENGTH: " + std::to_string(body.size()) + "\r\nCONNECTION: close\r\n\r\n";
    client.write((const uint8_t*)head.data(), head.size());
    client.write((const uint8_t*)body.data(), body.size());
    uint32_t started = millis();
    String line;
    while (millis() - started < 1500 && client.connected() && line.length() == 0) {
        if (client.available()) line = client.readStringUntil('\n');
        else delay(5);
    }
    client.stop();
    return line.startsWith("HTTP/1.1 2") || line.startsWith("HTTP/1.0 2");
}

uint32_t gAvtSeen = 0;
int gVolSeen = -1;
bool gMuteSeen = false;
uint32_t gFinishedSeen = 0;

/// Sends what changed (and the first event to new subscribers). Called from the task.
void deliverEvents() {
    struct Job {
        mr::Subscriptions::Entry entry;
        std::string body;
        uint32_t seq;
    };
    std::vector<Job> jobs;
    {
        kit::Guard g(gMutex);
        gSubs.expire((int64_t)(millis() / 1000));
        bool avtChanged = gTransport.version() != gAvtSeen;
        sp::ControllerState gs = group::controllerState();
        bool rcsChanged = gs.volume != gVolSeen || gs.muted != gMuteSeen;
        gAvtSeen = gTransport.version();
        gVolSeen = gs.volume;
        gMuteSeen = gs.muted;
        for (const ServiceInfo& s : kServices) {
            bool changed = std::string(s.name) == "AVTransport" ? avtChanged : std::string(s.name) == "RenderingControl" ? rcsChanged : false;
            std::string body;
            for (const mr::Subscriptions::Entry& e : gSubs.list(s.name)) {
                if (!changed && !e.initialPending) continue;
                if (body.empty()) body = eventBody(s.name);
                jobs.push_back({e, body, gSubs.nextSeq(e.sid)});
                gSubs.initialSent(e.sid);
            }
        }
    }
    for (const Job& j : jobs) {
        bool ok = sendNotify(j.entry.callback, j.entry.sid, j.seq, j.body);
        kit::Guard g(gMutex);
        if (ok) gSubs.delivered(j.entry.sid);
        else gSubs.failed(j.entry.sid);
    }
}

/// What the input says about the track of the control point: it ended, it failed, it was stopped from somewhere else.
void followInput() {
    kit::Guard g(gMutex);
    uint32_t finished = input_task::finishedCount();
    bool endedNow = finished != gFinishedSeen;
    gFinishedSeen = finished;
    mr::Transport::State st = gTransport.state();
    if (st != mr::Transport::State::Playing && st != mr::Transport::State::Paused) return;
    if (!input_task::urlFromControlPoint()) {  // the Stream tab or a controller took the input over
        gTransport.onEnded();
        return;
    }
    input_task::Status s = input_task::status();
    if (s.state == "error") gTransport.onError(s.error);
    else if (endedNow) gTransport.onEnded();
    else if (!s.wanted && st == mr::Transport::State::Playing) gTransport.onEnded();  // stopped by a controller (or the web page)
    else if (!s.wanted && st == mr::Transport::State::Paused) gTransport.stop();
}

// ---------------------------------------------------------------- SSDP

WiFiUDP gUdp;
bool gJoined = false;
uint32_t gLastAlive = 0;
// set when the station got an address again (after a loss of the Wi-Fi or a move to another access point): the multicast group is joined again, because the membership of the group may be
// gone with the old connection and the searches of the control points (YAACC) then do not arrive; the device is announced again as well
volatile bool gRejoin = false;

struct Reply {
    uint32_t due;
    IPAddress ip;
    uint16_t port;
    std::string st;
};
std::vector<Reply> gReplies;

void multicast(const std::string& text) {
    gUdp.beginPacket(IPAddress(239, 255, 255, 250), mr::kSsdpPort);
    gUdp.write((const uint8_t*)text.data(), text.size());
    gUdp.endPacket();
}

void announce(bool alive) {
    std::string loc = location();
    for (int round = 0; round < (alive ? 2 : 1); round++) {
        for (const std::string& nt : mr::ssdpTargets(gUuid)) {
            multicast(mr::ssdpNotify(nt, gUuid, loc, serverString(), alive));
            delay(5);
        }
        if (round == 0 && alive) delay(100);
    }
    gAnnounced = alive;
}

void ssdpStep(bool on) {
    bool network = WiFi.status() == WL_CONNECTED && !wifi_manager::accessPointActive();
    if (gRejoin) {
        gRejoin = false;
        if (gJoined) {
            gUdp.stop();
            gJoined = false;
            gAnnounced = false;
            gReplies.clear();
        }
    }
    if (!on || !network) {
        if (gJoined) {
            if (gAnnounced && network) announce(false);  // byebye
            gUdp.stop();
            gJoined = false;
            gAnnounced = false;
            gReplies.clear();
        }
        return;
    }
    if (!gJoined) {
        if (!gUdp.beginMulticast(IPAddress(239, 255, 255, 250), mr::kSsdpPort)) return;
        gJoined = true;
        gLastAlive = 0;
    }
    if (gLastAlive == 0 || millis() - gLastAlive > 300000) {
        gLastAlive = millis() | 1;
        announce(true);
        event_log::add("dlna: announced %s", location().c_str());
    }
    int n;
    while ((n = gUdp.parsePacket()) > 0) {
        char buf[512];
        int len = gUdp.read(buf, sizeof(buf) - 1);
        if (len <= 0) continue;
        buf[len] = 0;
        mr::SsdpSearch search;
        if (!mr::parseSsdpSearch(buf, search)) continue;
        for (const std::string& target : mr::ssdpMatches(search.st, gUuid)) {
            if (gReplies.size() >= 24) break;
            gReplies.push_back({millis() + (uint32_t)(esp_random() % (uint32_t)(search.mx * 1000)), gUdp.remoteIP(), (uint16_t)gUdp.remotePort(), target});
        }
    }
    for (size_t i = 0; i < gReplies.size();) {
        if ((int32_t)(millis() - gReplies[i].due) >= 0) {
            std::string answer = mr::ssdpResponse(gReplies[i].st, gUuid, location(), serverString());
            gUdp.beginPacket(gReplies[i].ip, gReplies[i].port);
            gUdp.write((const uint8_t*)answer.data(), answer.size());
            gUdp.endPacket();
            gReplies.erase(gReplies.begin() + (long)i);
        } else {
            i++;
        }
    }
}

void task(void*) {
    for (;;) {
        bool on = enabled();
        ssdpStep(on);
        if (on) {
            followInput();
            deliverEvents();
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

}  // namespace

void begin() {
    if (gMutex != nullptr) return;
    gMutex = xSemaphoreCreateMutex();
    uint8_t priv[32], pub[32];
    sendspin_device::loadIdentity(priv, pub);
    memset(priv, 0, sizeof(priv));
    gUuid = "uuid:" + mr::deviceUuid(pub);
    gSubs.setRandom([] { return esp_random(); });
    WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t) { gRejoin = true; }, ARDUINO_EVENT_WIFI_STA_GOT_IP);
    WebServer& server = web_core::server();
    static const char* headers[] = {"SOAPACTION", "CALLBACK", "NT", "TIMEOUT", "SID"};
    server.collectHeaders(headers, 5);
    server.on("/upnp/desc.xml", HTTP_GET, handleDescription);
    for (const ServiceInfo& s : kServices) {
        std::string base = std::string("/upnp/") + s.name;
        const ServiceInfo* info = &s;
        server.on((base + ".xml").c_str(), HTTP_GET, [info] { handleScpd(info->name); });
        server.on((base + "/control").c_str(), HTTP_POST, [info] { handleControl(*info); });
        server.on((base + "/event").c_str(), HTTP_SUBSCRIBE, [info] { handleSubscribe(*info); });
        server.on((base + "/event").c_str(), HTTP_UNSUBSCRIBE, handleUnsubscribe);
    }
    xTaskCreate(task, "dlna", 8192, nullptr, 2, nullptr);
}

Status status() {
    Status s;
    if (gMutex == nullptr) return s;
    s.enabled = enabled();
    kit::Guard g(gMutex);
    s.announced = gAnnounced;
    s.state = gTransport.stateName();
    s.title = gTransport.title();
    s.uri = gTransport.uri();
    s.error = gTransport.lastError();
    s.subscribers = (int)(gSubs.list("AVTransport").size() + gSubs.list("RenderingControl").size() + gSubs.list("ConnectionManager").size());
    s.actions = gActions;
    return s;
}

}  // namespace dlna
