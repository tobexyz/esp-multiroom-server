#include "player_link.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "event_log.h"
#include "kit_guard.h"
#include "server_session.h"
#include "state.h"
#include "store.h"
#include "ws.h"

namespace {

const size_t kQueueSlots = 24;      // chunks of 20 ms: about half a second
const size_t kSlotBytes = 3840;     // 20 ms of 48 kHz stereo 16 bit

/// The writes of the session to the socket as masked WebSocket frames (a client masks).
class Hooks : public sp::SessionHooks {
public:
    explicit Hooks(WiFiClient& client) : client_(client), failed_(false) {}
    void sendText(const std::string& text) override { frame(sp::kOpText, (const uint8_t*)text.data(), text.size()); }
    void sendBinary(const uint8_t* data, size_t len) override { frame(sp::kOpBinary, data, len); }
    int64_t nowMicros() override { return esp_timer_get_time(); }
    void randomBytes(uint8_t* out, size_t len) override { esp_fill_random(out, len); }
    void frame(uint8_t opcode, const uint8_t* data, size_t len) {
        uint8_t mask[4];
        esp_fill_random(mask, 4);
        write(sp::wsFrameMasked(opcode, data, len, mask));
    }
    void writeRaw(const std::string& text) { write(std::vector<uint8_t>(text.begin(), text.end())); }
    bool failed() const { return failed_; }

private:
    void write(const std::vector<uint8_t>& bytes) {
        size_t off = 0;
        uint32_t started = millis();
        while (off < bytes.size() && !failed_) {
            size_t n = client_.write(bytes.data() + off, bytes.size() - off);
            if (n == 0) {
                if (millis() - started > 2000 || !client_.connected()) failed_ = true;  // a player that does not read
                delay(2);
            } else {
                off += n;
            }
        }
    }
    WiFiClient& client_;
    bool failed_;
};

struct Listener : sp::ServerSessionListener {
    bool ready = false;
    std::string closed;
    void onReady() override { ready = true; }
    void onClosed(const std::string& reason) override { closed = reason; }
};

/// Reads the response head of the WebSocket upgrade. @return false on a timeout, a closed socket or too long a head
bool readHead(WiFiClient& client, std::string& head, std::string& rest) {
    uint32_t started = millis();
    head.clear();
    while (millis() - started < 5000 && client.connected()) {
        int avail = client.available();
        if (avail <= 0) {
            delay(5);
            continue;
        }
        uint8_t buf[256];
        int n = client.read(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
        if (n <= 0) continue;
        head.append((const char*)buf, (size_t)n);
        size_t end = head.find("\r\n\r\n");
        if (end != std::string::npos) {
            rest = head.substr(end + 4);
            head.resize(end + 4);
            return true;
        }
        if (head.size() > 4096) return false;
    }
    return false;
}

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
    if (!wantStream_) return;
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
    Hooks hooks(client);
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
    if (!readHead(client, head, rest) || !sp::wsClientCheck(head, key)) {
        setState("error", "the player did not accept the WebSocket");
        event_log::add("%s: no WebSocket", id_.c_str());
        kit::Guard g(mutex_);
        status_.connected = false;
        return false;
    }

    sp::ServerSessionConfig cfg;
    cfg.name = state::settings().deviceName;
    store::loadIdentity(cfg.staticPrivate, cfg.staticPublic);
    sp::ServerSession session(cfg, hooks);
    Listener listener;
    session.setListener(&listener);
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
        if (session.closed()) ended = true;

        if (session.active()) {
            if (!announced) {
                announced = true;
                good = true;
                setState("ready");
                kit::Guard g(mutex_);
                status_.name = session.client().name.empty() ? announcedName_ : session.client().name;
                event_log::add("%s: ready (%s)", id_.c_str(), session.client().productName.c_str());
            }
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
            }
            if (session.active()) status_.state = session.streaming() ? "streaming" : "ready";
        }
        delay(2);
    }
    std::string why = session.closed() ? session.closeReason() : (!client.connected() ? "the player closed the connection" : hooks.failed() ? "the player does not read" : "left the group");
    session.onDisconnected();
    event_log::add("%s: connection ended (%s)", id_.c_str(), why.c_str());
    kit::Guard g(mutex_);
    status_.connected = false;
    status_.streaming = false;
    status_.error = why;
    return good;
}
