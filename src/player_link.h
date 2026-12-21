// The link to one Sendspin player: a task that dials the player (the server-initiated mode), opens the WebSocket, runs the server session and sends the audio chunks
// that the engine hands over. One link per player of the group; it connects again by itself when the connection is lost.
#pragma once
#include <Arduino.h>
#include <IPAddress.h>
#include <WiFi.h>

#include <string>

#include "chunk_queue.h"
#include "player_feed.h"
#include "viz_feed.h"
#include "stream_engine.h"

class PlayerLink : public mr::ChunkMember {
public:
    struct Status {
        std::string id;
        std::string name;       // as the player says it in its hello, else the name it announced
        std::string state;      // waiting for the address, connecting, handshaking, ready, streaming, error
        std::string error;      // why the last connection ended
        bool enabled = false;
        bool connected = false;
        bool streaming = false;
        int volume = -1;
        int muted = -1;
        bool supportsVolume = false;
        bool supportsMute = false;
        uint32_t chunks = 0;
        uint32_t late = 0;      // chunks that were not sent in time
        uint32_t dropped = 0;   // chunks dropped because the player could not keep up
        uint32_t refused = 0;   // chunks the player's buffer had no room for
        uint32_t connections = 0;
        std::string codec;      // "flac" or "pcm" while a stream runs to this player
        bool visualizer = false;  // the device has the visualizer role (a display; it may be a player as well)
        bool player = false;      // ... the player role
        uint32_t vizFrames = 0;   // frames of the visualizer role sent
        uint32_t vizDropped = 0;  // frames that were dropped (past, or the buffer of the display was full)
    };

    explicit PlayerLink(const std::string& id);

    /// Starts the task.
    void begin();
    /// The address of the player as the last search found it.
    void setAddress(const IPAddress& ip, uint16_t port, const std::string& path, const std::string& announcedName);
    /// The group volume moved this player: the command goes out in a moment.
    void requestVolume(int percent);
    void requestMute(bool muted);
    /// The output delay of the operator for this player (0 to 5000 ms; -1: none, the player keeps its own).
    void requestDelay(int ms);
    /// In the group or not; a link that is not enabled disconnects.
    void setEnabled(bool enabled);
    bool enabled() const { return enabled_; }
    const std::string& id() const { return id_; }
    Status status();

    // the stream (called by the engine's task)
    bool onStart(const sp::PcmFormat& format) override;
    void onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) override;
    void onClear() override;
    void onEnd() override;

private:
    static void trampoline(void* self) { static_cast<PlayerLink*>(self)->run(); }
    void run();
    bool serve(WiFiClient& client);
    void setState(const char* state, const std::string& error = std::string());

    std::string id_;
    volatile bool enabled_ = false;
    volatile uint32_t addressVersion_ = 0;
    bool noWebSocketLogged_ = false;  // "no WebSocket" is written to the log once, not at every try
    volatile bool notAPlayer_ = false;  // the last connection ended because the device asks for no role this server serves: it is tried only every five minutes

    SemaphoreHandle_t mutex_ = nullptr;  // everything below
    IPAddress ip_;
    uint16_t port_ = 8928;
    std::string path_ = "/sendspin";
    std::string announcedName_;
    mr::ChunkQueue* queue_ = nullptr;
    /// The mutex of the feed (the engine's task and this link's task meet there); not mutex_, so that the two never nest.
    class FeedMutex : public mr::FeedLock, public sp::VizLock {
    public:
        FeedMutex() : handle_(xSemaphoreCreateMutex()) {}
        void lock() override { xSemaphoreTake(handle_, portMAX_DELAY); }
        void unlock() override { xSemaphoreGive(handle_); }

    private:
        SemaphoreHandle_t handle_;
    };
    FeedMutex feedLock_;
    FeedMutex vizLock_;
    sp::VizFeed viz_;  // the frames of the visualizer role, if the device has it
    mr::PlayerFeed* feed_ = nullptr;  // the commands of the stream, the chunks, volume and mute (see player_feed.h)
    Status status_;
};
