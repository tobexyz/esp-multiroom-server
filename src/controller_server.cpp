#include "controller_server.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <atomic>

#include "clients.h"
#include "event_log.h"
#include "group.h"
#include "hash.h"
#include "server_session.h"
#include "sp_base64.h"
#include "state.h"
#include "identity.h"
#include "store.h"
#include "ws.h"
#include "ws_hooks.h"

namespace controller_server {

namespace {

WiFiServer gServer(kPort);
std::atomic<int> gConnected{0};

struct Listener : clients::Listener {
    explicit Listener(const std::string& groupId) : clients::Listener("controller"), groupId_(groupId) {}
    void onControllerCommand(const sp::ControllerCommand& c) override { group::handleCommand(c); }
    void onGroupCommand(const sp::GroupCommand& c) override { group::handleGroupCommand(c, groupId_); }

private:
    std::string groupId_;
};

/// The id of the group: stable over restarts (the hash of the key of this device), 43 characters of base64url.
std::string groupId(const uint8_t publicKey[32]) {
    uint8_t digest[32];
    sp::sha256(publicKey, 32, digest);
    return sp::base64UrlEncode(digest, 32);
}

void serve(WiFiClient* heapClient) {
    WiFiClient client = *heapClient;
    delete heapClient;
    client.setNoDelay(true);
    client.setTimeout(2);
    event_log::add("controller from %s", client.remoteIP().toString().c_str());
    SocketHooks hooks(client, false);  // a server of the WebSocket does not mask its frames
    std::string request, rest;
    if (!readHttpHead(client, request, rest)) {
        event_log::add("controller: no request");
        client.stop();
        return;
    }
    sp::WsAccept accepted = sp::wsAccept(request, kPath);
    hooks.writeRaw(accepted.response);
    if (!accepted.ok) {
        client.stop();
        return;
    }
    mr::Settings settings = state::settings();
    sp::ServerSessionConfig cfg;
    cfg.name = settings.deviceName;
    sendspin_device::loadIdentity(cfg.staticPrivate, cfg.staticPublic);
    cfg.servePlayer = false;
    cfg.serveController = true;
    cfg.serveMetadata = true;  // a controller that also shows what plays (YAACC does) gets the title
    cfg.serveGroup = true;     // a controller that manages the players (the role _yaacc_group@v1) is told them and may add and remove
    cfg.groupId = groupId(cfg.staticPublic);
    cfg.groupName = settings.deviceName;
    clients::Provider provider("");  // a controller is never approved by a name: the operator pairs it or approves it
    cfg.credentials = &provider;
    sp::ServerSession session(cfg, hooks);
    Listener listener(cfg.groupId);
    listener.attach(&session);
    session.setListener(&listener);
    clients::Live live("controller");
    session.setControllerState(group::controllerState());
    session.setMetadata(group::trackMetadata());
    session.setGroupState(group::managerState(cfg.groupId));
    session.setGroup(group::playing(), settings.deviceName);
    sp::WsReader reader(1 << 14, true);  // the frames of a client are masked
    session.start();
    if (!rest.empty()) reader.feed((const uint8_t*)rest.data(), rest.size());
    bool ended = false;
    uint32_t lastState = 0, lastPublish = 0, heldSince = 0;
    while (!ended && client.connected() && !hooks.failed() && state::settings().controller) {
        int avail = client.available();
        if (avail > 0) {
            uint8_t buf[512];
            int n = client.read(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
            if (n > 0) reader.feed(buf, (size_t)n);
        }
        while (!ended) {
            sp::WsReader::Event e = reader.next();
            if (e == sp::WsReader::None) break;
            if (e == sp::WsReader::Message) session.onMessage(reader.isText(), reader.data().data(), reader.data().size());
            else if (e == sp::WsReader::Ping) hooks.frame(sp::kOpPong, reader.data().data(), reader.data().size());
            else if (e == sp::WsReader::Pong) {
            } else ended = true;
            if (session.closed()) ended = true;
        }
        session.tick();
        live.apply(session);
        if (session.closed()) ended = true;
        if (millis() - lastPublish > 500) {
            lastPublish = millis();
            live.update(session);
        }
        // a client that waits for pairing or approval keeps one of the places; not for ever
        if (session.phase() == sp::ServerSession::Held) {
            if (heldSince == 0) heldSince = millis() | 1;
            else if (millis() - heldSince > 600000) ended = true;
        } else {
            heldSince = 0;
        }
        if (session.active() && millis() - lastState > 300) {
            lastState = millis();
            session.setControllerState(group::controllerState());  // sent only when it changed
            session.setMetadata(group::trackMetadata());           // likewise (a moving position is not a change)
            session.setGroupState(group::managerState(cfg.groupId));  // likewise: the players that connect or fail
            session.setGroup(group::playing(), state::settings().deviceName);
        }
        delay(5);
    }
    std::string why = session.closed() ? session.closeReason() : "closed";
    session.onDisconnected();
    // the stack that the task of the controllers never used
    event_log::add("controller ended (%s); blk %uK stk %uK", why.c_str(), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
                   (unsigned)(uxTaskGetStackHighWaterMark(nullptr) / 1024));
    client.stop();
}

// One task serves the controllers, one at a time (a second one waits in the queue of the socket until the first has gone). It used to make a task of 12 KB for every connection and free it
// again: the phone connects again every few minutes, and each time the stack was taken from the internal memory when it was low and cut it into pieces (the lowest points of 280 and 468 bytes
// came with the connection of the phone). Now the stack is made once, at the start, when the memory is whole.
void acceptTask(void*) {
    gServer.begin();
    gServer.setNoDelay(true);
    for (;;) {
        WiFiClient client = gServer.available();
        if (!client) {
            delay(20);
            continue;
        }
        if (!state::settings().controller) {
            client.stop();
            continue;
        }
        gConnected++;
        serve(new WiFiClient(client));  // serve() takes the client and deletes this copy
        gConnected--;
    }
}

}  // namespace

void start() {
    static bool started = false;
    if (started) return;
    started = true;
    xTaskCreate(acceptTask, "controller", 12288, nullptr, 3, nullptr);
}

int connected() { return gConnected; }

}  // namespace controller_server
