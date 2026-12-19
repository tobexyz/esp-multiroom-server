// The link to one Sendspin player: a task that dials the player (the server-initiated mode), opens the WebSocket, runs the server session and sends the audio chunks
// that the engine hands over. One link per player of the group; it connects again by itself when the connection is lost.
#pragma once
#include <Arduino.h>
#include <IPAddress.h>
#include <WiFi.h>

#include <string>

#include "chunk_queue.h"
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
    };

    explicit PlayerLink(const std::string& id);

    /// Starts the task.
    void begin();
    /// The address of the player as the last search found it.
    void setAddress(const IPAddress& ip, uint16_t port, const std::string& path, const std::string& announcedName);
    /// The player joins a stream that runs: it starts at once and gets the chunks from now on.
    void joinStream(const sp::PcmFormat& format);
    /// The group volume moved this player: the command goes out in a moment.
    void requestVolume(int percent);
    void requestMute(bool muted);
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

    SemaphoreHandle_t mutex_ = nullptr;  // everything below
    IPAddress ip_;
    uint16_t port_ = 8928;
    std::string path_ = "/sendspin";
    std::string announcedName_;
    mr::ChunkQueue* queue_ = nullptr;
    bool ready_ = false;       // the session is active: chunks are kept only then (before, they would only be late)
    bool wantStream_ = false;  // a stream is running and this link takes part
    bool streamStart_ = false; // a start to tell the player
    bool cmdClear_ = false;
    bool cmdEnd_ = false;
    int pendingVolume_ = -1;
    int pendingMute_ = -1;
    sp::PcmFormat format_;
    Status status_;
};
