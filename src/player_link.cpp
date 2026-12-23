#include "player_link.h"

#include "backoff.h"
#include "buffer_plan.h"

#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_timer.h>

#include "clients.h"
#include "event_log.h"
#include "kit_guard.h"
#include "server_session.h"
#include "state.h"
#include "stream.h"
#include "identity.h"
#include "store.h"
#include "ws.h"
#include "ws_hooks.h"

namespace {

const size_t kSlotBytes = 3840;     // 20 ms of 48 kHz stereo 16 bit

struct Listener : clients::Listener {
    explicit Listener(const std::string& source) : clients::Listener(source) {}
    bool ready = false;
    std::string closed;
    void onReady() override { ready = true; }
    void onClosed(const std::string& reason) override { closed = reason; }
};

/// "heap 120K blk 45K stk 9K": the free internal heap, its largest block, and the stack of this task that was never used (the log lines are cut at about 110 characters, so this
/// is short). It shows whether the players (each has a task with a 16 KB stack) take the memory that an https connection to the radio needs.
std::string memoryNote() {
    char text[48];
    snprintf(text, sizeof(text), "heap %uK blk %uK stk %uK", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(uxTaskGetStackHighWaterMark(nullptr) / 1024));
    return text;
}

}  // namespace

PlayerLink::PlayerLink(const std::string& id) : id_(id) {
    mutex_ = xSemaphoreCreateMutex();
    status_.id = id;
    status_.state = "waiting for the address";
    // the queue between the engine and this link holds the buffer at the players (see buffer_plan.h) and some more for a socket that stalls
    size_t slots = (size_t)mr::playerQueueSlots(state::settings().bufferMs);
    uint8_t* memory = (uint8_t*)heap_caps_malloc(slots * kSlotBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory == nullptr) slots = 24;  // no PSRAM for it: a short queue in the heap
    queue_ = memory != nullptr ? new mr::ChunkQueue(slots, kSlotBytes, memory) : new mr::ChunkQueue(slots, kSlotBytes);
    feed_ = new mr::PlayerFeed(*queue_, feedLock_);
    viz_.setLock(&vizLock_);
}

// 10 KB: 7 KB were used at most on the board (the log line says how much is never used; 12 KB left 5 KB unused)
void PlayerLink::begin() { xTaskCreate(trampoline, "link", 10240, this, 4, nullptr); }

void PlayerLink::setAddress(const IPAddress& ip, uint16_t port, const std::string& path, const std::string& announcedName) {
    kit::Guard g(mutex_);
    if (!(ip_ == ip) || port_ != port) addressVersion_++;
    ip_ = ip;
    port_ = port;
    path_ = path.empty() ? "/sendspin" : path;
    announcedName_ = announcedName;
    if (status_.name.empty()) status_.name = announcedName;
}

void PlayerLink::setEnabled(bool enabled) {
    enabled_ = enabled;
    feed_->setEnabled(enabled);
}

void PlayerLink::requestVolume(int percent) { feed_->requestVolume(percent); }

void PlayerLink::requestMute(bool muted) { feed_->requestMute(muted); }

void PlayerLink::requestDelay(int ms) { feed_->setDelay(ms); }

PlayerLink::Status PlayerLink::status() {
    mr::PlayerFeed::Stats f = feed_->stats();
    kit::Guard g(mutex_);
    Status s = status_;
    s.enabled = enabled_;
    s.dropped = (uint32_t)f.dropped;
    s.chunks = f.chunks;
    s.late = f.late;
    s.codec = f.codec;
    if (!f.error.empty() && s.error.empty()) s.error = f.error;
    return s;
}

void PlayerLink::setState(const char* state, const std::string& error) {
    kit::Guard g(mutex_);
    status_.state = state;
    if (!error.empty()) status_.error = error;
}

bool PlayerLink::onStart(const sp::PcmFormat& format) { return feed_->onStart(format); }

void PlayerLink::onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) { feed_->onChunk(timestampMicros, pcm, len); }

void PlayerLink::onClear() { feed_->onClear(); }

void PlayerLink::onEnd() { feed_->onEnd(); }

void PlayerLink::run() {
    mr::Backoff backoff;
    for (;;) {
        if (!enabled_) {
            setState("not in the group");
            backoff.reset();
            vTaskDelay(pdMS_TO_TICKS(300));
            continue;
        }
        IPAddress ip;
        uint16_t port;
        std::string path;
        uint32_t version;
        {
            kit::Guard g(mutex_);
            ip = ip_;
            port = port_;
            path = path_;
            version = addressVersion_;
        }
        if (ip == IPAddress((uint32_t)0)) {
            setState("waiting for the address");
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        WiFiClient client;
        client.setTimeout(2);
        setState("connecting");
        bool wasGood = false;
        if (client.connect(ip, port, 4000)) {
            client.setNoDelay(true);
            wasGood = serve(client);
            client.stop();
            setState("waiting to connect again");
        } else {
            setState("waiting to connect again", "cannot connect to " + std::string(ip.toString().c_str()));
        }
        if (wasGood) {
            backoff.reset();  // it worked for a while: the next try is soon
            notAPlayer_ = false;
        }
        int wait = backoff.nextWaitSeconds(notAPlayer_);
        // the wait ends early when the group no longer wants this player or the search found it at another address (it is back, or moved)
        for (int i = 0; i < wait * 10 && enabled_; i++) {
            if (addressVersion_ != version) {
                backoff.reset();
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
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
        if (!noWebSocketLogged_) {  // a device that serves another server turns this one away at every try: said once
            noWebSocketLogged_ = true;
            event_log::add("%s: no WebSocket (busy with another server? tried again every few seconds, not logged again)", id_.c_str());
        }
        kit::Guard g(mutex_);
        status_.connected = false;
        return false;
    }

    sp::ServerSessionConfig cfg;
    cfg.name = state::settings().deviceName;
    sendspin_device::loadIdentity(cfg.staticPrivate, cfg.staticPublic);
    clients::Provider provider(id_);  // the credentials: the pairing record, a token, the approval (a selected player is approved)
    cfg.credentials = &provider;
    cfg.serveVisualizer = stream::vizReady() && state::visualizerEnabled();  // a display (the music visualizer) gets the analysis of the audio; a player gets the stream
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
    bool vizAdded = false;
    feed_->setTimer([]() -> int64_t { return esp_timer_get_time(); });
    mr::PlayerFeed::Stats before = feed_->stats();
    uint64_t windowStart = esp_timer_get_time(), stepUs = 0, sleepUs = 0, loops = 0, writeUs = 0;  // where this task spends its time: logged every 10 s when it is much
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
                if (session.client().hasPlayer) feed_->setReady(true);  // a display has no stream of audio
                noWebSocketLogged_ = false;
                kit::Guard g(mutex_);
                status_.name = session.client().name.empty() ? announcedName_ : session.client().name;
                event_log::add("%s: ready (%s); %s", id_.c_str(), session.client().productName.c_str(), memoryNote().c_str());
            }
            if (session.client().hasPlayer) {
                feed_->setFlac(state::flacEnabled());
                uint64_t t0 = esp_timer_get_time();
                feed_->step(session, (int64_t)t0);  // the volume and mute, the commands of the stream, the chunks
                stepUs += (uint64_t)esp_timer_get_time() - t0;
            }
            if (session.visualizerActive()) {
                if (!vizAdded) {
                    vizAdded = true;
                    stream::viz().add(&viz_);
                    event_log::add("%s: visualizer", id_.c_str());
                }
                sp::SessionVizOut out(session);
                viz_.pump(out, stream::viz().playing());  // starts, updates and ends the stream of the role; sends the frames that the analysis made
            }
        }
        if (millis() - lastPublish > 500) {
            lastPublish = millis();
            kit::Guard g(mutex_);
            status_.streaming = session.streaming() || session.visualizerStreaming();
            status_.player = session.client().hasPlayer;
            status_.visualizer = session.visualizerActive();
            status_.vizFrames = viz_.sent();
            status_.vizDropped = viz_.dropped();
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
                status_.state = (session.streaming() || session.visualizerStreaming()) ? "streaming" : "ready";
            } else if (session.phase() == sp::ServerSession::Held) {
                status_.state = session.hold() == sp::Hold::ApprovalRequired ? "waiting for your approval" : "waiting for pairing";
            }
            live.update(session);
        }
        uint64_t s0 = esp_timer_get_time();
        delay(2);
        uint64_t now = esp_timer_get_time();
        sleepUs += now - s0;
        loops++;
        if (now - windowStart >= 10000000) {
            uint64_t span = now - windowStart;
            unsigned busy = (unsigned)(100 - sleepUs * 100 / span);
            mr::PlayerFeed::Stats nowStats = feed_->stats();
            writeUs += hooks.takeWriteMicros();
            unsigned copy = (unsigned)((nowStats.copyMicros - before.copyMicros) * 100 / span);
            unsigned flac = (unsigned)((nowStats.encodeMicros - before.encodeMicros) * 100 / span);
            unsigned write = (unsigned)(writeUs * 100 / span);
            unsigned chunks = (unsigned)(stepUs * 100 / span);
            unsigned sign = chunks > copy + flac + write ? chunks - copy - flac - write : 0;  // framing, the encryption and the tag, the other work of the step
            if (busy >= 30) event_log::add("%s: link %u%% (copy %u, flac %u, write %u, sign %u, rest %u) %u/s", id_.c_str(), busy, copy, flac, write, sign, busy > chunks ? busy - chunks : 0, (unsigned)(loops * 1000000 / span));
            before = nowStats;
            writeUs = 0;
            windowStart = now;
            stepUs = sleepUs = loops = 0;
        }
    }
    std::string why = session.closed() ? session.closeReason() : (!client.connected() ? "the player closed the connection" : hooks.failed() ? "the player does not read" : "left the group");
    if (!good && session.closed() && session.closeReason() == "no role to serve") {
        notAPlayer_ = true;
        why = "this device is not a player (it asks for no audio role)";
    }
    if (vizAdded) {
        stream::viz().remove(&viz_);
        viz_.reset();
    }
    session.onDisconnected();
    event_log::add("%s: connection ended (%s); %s", id_.c_str(), why.c_str(), memoryNote().c_str());
    feed_->connectionEnded();
    kit::Guard g(mutex_);
    status_.connected = false;
    status_.streaming = false;
    status_.error = why;
    return good;
}
