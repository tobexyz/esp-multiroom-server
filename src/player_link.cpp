#include "player_link.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "clients.h"
#include "event_log.h"
#include "kit_guard.h"
#include "server_session.h"
#include "state.h"
#include "store.h"
#include "ws.h"
#include "ws_hooks.h"

namespace {

const size_t kQueueSlots = 24;      // chunks of 20 ms: about half a second
const size_t kSlotBytes = 3840;     // 20 ms of 48 kHz stereo 16 bit

struct Listener : clients::Listener {
    explicit Listener(const std::string& source) : clients::Listener(source) {}
    bool ready = false;
    std::string closed;
    void onReady() override { ready = true; }
    void onClosed(const std::string& reason) override { closed = reason; }
};

}  // namespace

PlayerLink::PlayerLink(const std::string& id) : id_(id) {
    mutex_ = xSemaphoreCreateMutex();
    status_.id = id;
    status_.state = "waiting for the address";
    uint8_t* memory = (uint8_t*)heap_caps_malloc(kQueueSlots * kSlotBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    queue_ = new mr::ChunkQueue(kQueueSlots, kSlotBytes, memory);
    if (memory == nullptr) queue_ = new mr::ChunkQueue(kQueueSlots, kSlotBytes);  // its own memory in the heap
}

void PlayerLink::begin() { xTaskCreate(trampoline, "link", 16384, this, 4, nullptr); }

void PlayerLink::setAddress(const IPAddress& ip, uint16_t port, const std::string& path, const std::string& announcedName) {
    kit::Guard g(mutex_);
    if (!(ip_ == ip) || port_ != port) addressVersion_++;
    ip_ = ip;
    port_ = port;
    path_ = path.empty() ? "/sendspin" : path;
    announcedName_ = announcedName;
    if (status_.name.empty()) status_.name = announcedName;
}

void PlayerLink::setEnabled(bool enabled) { enabled_ = enabled; }

void PlayerLink::requestVolume(int percent) {
    kit::Guard g(mutex_);
    pendingVolume_ = percent;
}

void PlayerLink::requestMute(bool muted) {
    kit::Guard g(mutex_);
    pendingMute_ = muted ? 1 : 0;
}

void PlayerLink::joinStream(const sp::PcmFormat& format) {
    kit::Guard g(mutex_);
    format_ = format;
    wantStream_ = true;
    streamStart_ = true;
}

PlayerLink::Status PlayerLink::status() {
    kit::Guard g(mutex_);
    Status s = status_;
    s.enabled = enabled_;
    s.dropped = (uint32_t)queue_->dropped();
    return s;
}

void PlayerLink::setState(const char* state, const std::string& error) {
    kit::Guard g(mutex_);
    status_.state = state;
    if (!error.empty()) status_.error = error;
}

bool PlayerLink::onStart(const sp::PcmFormat& format) {
    if (!enabled_) return false;
    kit::Guard g(mutex_);
    format_ = format;
    wantStream_ = true;
    streamStart_ = true;
    cmdClear_ = false;
    queue_->clear();
    return true;
}

void PlayerLink::onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) {
    kit::Guard g(mutex_);
    if (!wantStream_ || !ready_) return;  // a player that is not connected yet: the chunks would be late, they are not counted as dropped
    queue_->push(timestampMicros, pcm, len);
}

void PlayerLink::onClear() {
    kit::Guard g(mutex_);
    cmdClear_ = true;
    wantStream_ = false;
    queue_->clear();
}

void PlayerLink::onEnd() {
    kit::Guard g(mutex_);
    cmdEnd_ = true;
    wantStream_ = false;
    queue_->clear();
}

void PlayerLink::run() {
    int backoff = 2;
    for (;;) {
        if (!enabled_) {
            setState("not in the group");
            vTaskDelay(pdMS_TO_TICKS(300));
            continue;
        }
        IPAddress ip;
        uint16_t port;
        std::string path;
        {
            kit::Guard g(mutex_);
            ip = ip_;
            port = port_;
            path = path_;
        }
        if (ip == IPAddress((uint32_t)0)) {
            setState("waiting for the address");
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        WiFiClient client;
        client.setTimeout(2);
        setState("connecting");
        if (!client.connect(ip, port, 4000)) {
            setState("waiting to connect again", "cannot connect to " + std::string(ip.toString().c_str()));
            for (int i = 0; i < backoff * 10 && enabled_; i++) vTaskDelay(pdMS_TO_TICKS(100));
            backoff = backoff < 16 ? backoff * 2 : 16;
            continue;
        }
        client.setNoDelay(true);
        bool wasGood = serve(client);
        client.stop();
        backoff = wasGood ? 2 : (backoff < 16 ? backoff * 2 : 16);
        setState("waiting to connect again");
        for (int i = 0; i < backoff * 10 && enabled_; i++) vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/// One connection. @return true if the player became active (the connection was good for something)
bool PlayerLink::serve(WiFiClient& client) {
    SocketHooks hooks(client, true);  // a client of the WebSocket masks its frames
    std::string host, path;
    uint16_t port;
    {
        kit::Guard g(mutex_);
        host = ip_.toString().c_str();
        port = port_;
        path = path_;
        status_.connections++;
        status_.connected = true;
    }
    setState("handshaking");
    uint8_t random[16];
    esp_fill_random(random, 16);
    std::string key = sp::wsClientKey(random);
    hooks.writeRaw(sp::wsClientRequest(host, port, path, key));
    std::string head, rest;
    if (!readHttpHead(client, head, rest) || !sp::wsClientCheck(head, key)) {
        setState("error", "the player did not accept the WebSocket");
        event_log::add("%s: no WebSocket", id_.c_str());
        kit::Guard g(mutex_);
        status_.connected = false;
        return false;
    }

    sp::ServerSessionConfig cfg;
    cfg.name = state::settings().deviceName;
    store::loadIdentity(cfg.staticPrivate, cfg.staticPublic);
    clients::Provider provider(id_);  // the credentials: the pairing record, a token, the approval (a selected player is approved)
    cfg.credentials = &provider;
    sp::ServerSession session(cfg, hooks);
    Listener listener("player " + id_);
    listener.attach(&session);
    session.setListener(&listener);
    clients::Live live("player " + id_);
    sp::WsReader reader(1 << 16, false);  // the frames of the player are not masked
    session.start();
    if (!rest.empty()) reader.feed((const uint8_t*)rest.data(), rest.size());
    bool good = false;
    bool ended = false;
    uint32_t lastPublish = 0;
    bool announced = false;
    while (!ended && client.connected() && !hooks.failed() && enabled_) {
        int avail = client.available();
        if (avail > 0) {
            uint8_t buf[1024];
            int n = client.read(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
            if (n > 0) reader.feed(buf, (size_t)n);
        }
        while (!ended) {
            sp::WsReader::Event e = reader.next();
            if (e == sp::WsReader::None) break;
            if (e == sp::WsReader::Message) {
                session.onMessage(reader.isText(), reader.data().data(), reader.data().size());
            } else if (e == sp::WsReader::Ping) {
                hooks.frame(sp::kOpPong, reader.data().data(), reader.data().size());
            } else if (e == sp::WsReader::Pong) {
                // nothing to do
            } else {
                ended = true;
            }
            if (session.closed()) ended = true;
        }
        session.tick();
        live.apply(session);  // the operator's commands: approve, pair with a token, unpair
        if (session.closed()) ended = true;

        if (session.active()) {
            if (!announced) {
                announced = true;
                good = true;
                setState("ready");
                kit::Guard g(mutex_);
                ready_ = true;
                status_.name = session.client().name.empty() ? announcedName_ : session.client().name;
                event_log::add("%s: ready (%s)", id_.c_str(), session.client().productName.c_str());
            }
            // the volume and the mute that the group (a controller) asked for
            int volume = -1, mute = -1;
            {
                kit::Guard g(mutex_);
                volume = pendingVolume_;
                mute = pendingMute_;
                pendingVolume_ = pendingMute_ = -1;
            }
            if (volume >= 0) session.sendVolume(volume);
            if (mute >= 0) session.sendMute(mute != 0);
            // the commands of the stream, in the order of the engine
            bool start = false, clear = false, end = false;
            sp::PcmFormat format;
            {
                kit::Guard g(mutex_);
                start = streamStart_;
                clear = cmdClear_;
                end = cmdEnd_;
                streamStart_ = cmdClear_ = cmdEnd_ = false;
                format = format_;
            }
            if (end || clear) {
                if (end) session.endStream();
                else session.clearStream(false, 0);
            }
            if (start) {
                bool ok = session.startStream(sp::OfferedFormat{"pcm", format});
                if (!ok) {
                    event_log::add("%s: does not take %d Hz PCM", id_.c_str(), format.sampleRate);
                    kit::Guard g(mutex_);
                    wantStream_ = false;
                    status_.error = "the player does not take this format";
                }
            }
            // a player that joined while a stream runs: it starts at once and gets the chunks from now on
            bool joined = false;
            {
                kit::Guard g(mutex_);
                joined = wantStream_ && !session.streaming();
                format = format_;
            }
            if (joined && !start) session.startStream(sp::OfferedFormat{"pcm", format});

            // the chunks: only those that can still be played
            for (int i = 0; i < 8; i++) {
                int64_t ts = 0;
                std::vector<uint8_t> copy;
                {
                    kit::Guard g(mutex_);
                    const mr::ChunkQueue::Item* item = queue_->front();
                    if (item == nullptr) break;
                    ts = item->timestamp;
                    copy.assign(item->data, item->data + item->length);
                }
                if (!session.streaming() || ts <= esp_timer_get_time()) {  // too late to play
                    kit::Guard g(mutex_);
                    queue_->pop();
                    if (session.streaming()) status_.late++;
                    continue;
                }
                if (!session.sendChunk(ts, copy.data(), copy.size())) break;  // the player's buffer is full: again in a moment
                kit::Guard g(mutex_);
                queue_->pop();
                status_.chunks++;
            }
        }
        if (millis() - lastPublish > 500) {
            lastPublish = millis();
            kit::Guard g(mutex_);
            status_.streaming = session.streaming();
            status_.refused = session.stats().refused;
            if (session.playerState().known) {
                status_.volume = session.playerState().volume;
                status_.muted = session.playerState().muted ? 1 : 0;
                status_.supportsVolume = false;
                status_.supportsMute = false;
                for (const std::string& c : session.playerState().commands) {
                    if (c == "volume") status_.supportsVolume = true;
                    if (c == "mute") status_.supportsMute = true;
                }
            }
            if (session.active()) {
                status_.state = session.streaming() ? "streaming" : "ready";
            } else if (session.phase() == sp::ServerSession::Held) {
                status_.state = session.hold() == sp::Hold::ApprovalRequired ? "waiting for your approval" : "waiting for pairing";
            }
            live.update(session);
        }
        delay(2);
    }
    std::string why = session.closed() ? session.closeReason() : (!client.connected() ? "the player closed the connection" : hooks.failed() ? "the player does not read" : "left the group");
    session.onDisconnected();
    event_log::add("%s: connection ended (%s)", id_.c_str(), why.c_str());
    kit::Guard g(mutex_);
    ready_ = false;
    queue_->clear();
    status_.connected = false;
    status_.streaming = false;
    status_.error = why;
    return good;
}
