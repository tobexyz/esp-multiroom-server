// What stands between the stream engine and the server session of one player: the engine hands over the commands of the stream (start, clear, end) and the chunks
// (timestamp and PCM) from its own task; the task of the link takes them in {@link #step()} and gives them to the session. A queue of equal slots holds the chunks
// (the oldest is dropped when the player is slow), a chunk that can no longer be played in time is not sent, a player that joins a running stream starts at once, and
// the volume and the mute of the group wait here until the link sends them. A player that takes FLAC gets FLAC: the chunk is encoded here, on the task of its link
// (the queue keeps PCM), about half of the bytes of PCM for music. Plain C++: the two tasks are kept apart by the {@link FeedLock} of the owner.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "chunk_queue.h"
#include "flac_encoder.h"
#include "server_session.h"
#include "stream_engine.h"

namespace mr {

/// The mutex of the owner (a no-op in the tests on the computer).
class FeedLock {
public:
    virtual ~FeedLock() {}
    virtual void lock() = 0;
    virtual void unlock() = 0;
};

/// The codec for a stream: the first of the formats the player listed (its preference first, as the protocol says) that covers {@code format} and that this server can
/// make: "pcm", or "flac" if {@code flacAllowed} (and 16 bit, one or two channels). Empty: the player offers nothing that fits.
std::string chooseCodec(const std::vector<sp::OfferedFormat>& offers, const sp::PcmFormat& format, bool flacAllowed);

class PlayerFeed : public ChunkMember {
public:
    struct Stats {
        uint32_t chunks = 0;    // sent to the player
        uint32_t late = 0;      // not sent: no longer in time
        uint64_t dropped = 0;   // dropped from the queue because the player could not keep up
        std::string error;      // why the player does not take the stream (empty: it does)
        uint32_t encoded = 0;   // FLAC frames made (a chunk that the player's buffer takes later is encoded once)
        std::string codec;      // what the stream to this player is: "flac" or "pcm" (empty: no stream yet)
        uint32_t copies = 0;    // chunks copied out of the queue (a chunk that the player's buffer takes later is copied once)
        uint64_t copyMicros = 0;    // the time spent in the copies and in the FLAC encoder, when a timer is set (see setTimer)
        uint64_t encodeMicros = 0;
    };

    PlayerFeed(ChunkQueue& queue, FeedLock& lock) : queue_(queue), lock_(lock) { copy_.reserve(kBulkBytes); }

    /// The buffers of the feed hold a chunk of 20 ms (3840 bytes). The Arduino core keeps a block of up to 4096 bytes in the internal memory, which an https connection to the radio
    /// and the web server need, and puts a bigger one in the PSRAM: these are made a little bigger than that. (Where malloc has another rule this costs a few hundred bytes.)
    static const size_t kBulkBytes = 4100;

    /// A feed that is not enabled refuses every stream (the player is not in the group).
    void setEnabled(bool enabled) { enabled_ = enabled; }
    /// Whether a player that takes FLAC gets FLAC (the default) or PCM; it applies from the next start of a stream.
    void setFlac(bool allowed);
    /// The session of the player is active: chunks are kept only then (before, they would only be late).
    void setReady(bool ready);
    /// The connection ended: the queue is emptied.
    void connectionEnded();

    // ChunkMember: called from the task of the engine
    bool onStart(const sp::PcmFormat& format) override;
    void onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) override;
    void onClear() override;
    void onEnd() override;

    void requestVolume(int percent);
    void requestMute(bool muted);
    /// The output delay of this player that the operator chose (0 to 5000 ms), -1: none, the player keeps its own. It goes out with the next step and again after each
    /// new connection, as long as it is set.
    void setDelay(int ms);

    /// Call from the task of the link while its session is active: the volume and mute, the commands of the stream in the order of the engine, a join, and the chunks
    /// that can still be played (the ones that wait are sent as far as the player's buffer takes them).
    void step(sp::ServerSession& session, int64_t nowMicros);

    /// A clock in microseconds for the measurement of where the time of a step goes (the copies and the FLAC encoder); without it nothing is measured.
    void setTimer(int64_t (*nowMicros)()) { timer_ = nowMicros; }

    Stats stats();

private:
    /// stream/start for the player: FLAC if allowed and the player offers the format as FLAC, else PCM. @return false if the player takes neither
    bool beginStream(sp::ServerSession& session, const sp::PcmFormat& format);

    ChunkQueue& queue_;
    FeedLock& lock_;
    bool enabled_ = false;
    bool ready_ = false;
    bool wantStream_ = false;   // a stream runs and this player takes part
    bool streamStart_ = false;  // a start to tell the player
    bool cmdClear_ = false;
    bool cmdEnd_ = false;
    int pendingVolume_ = -1;
    int pendingMute_ = -1;
    int delay_ = -1;
    bool delayDirty_ = false;
    sp::PcmFormat format_;
    uint32_t chunks_ = 0;
    uint32_t late_ = 0;
    uint32_t encoded_ = 0;
    uint32_t copies_ = 0;
    uint64_t copyUs_ = 0, encodeUs_ = 0;
    int64_t (*timer_)() = nullptr;
    std::string error_;
    bool flacAllowed_ = true;
    std::string codec_;
    // used by the task of the link only
    std::unique_ptr<sp::FlacEncoder> encoder_;  // made once and kept (its buffers are allocated once: no churn of the heap at every start of a stream)
    bool flacStream_ = false;                   // the stream that runs is FLAC
    std::vector<uint8_t> copy_;                 // the chunk that is offered, kept between the steps
    int64_t copyTs_ = 0;
    bool haveCopy_ = false;  // copy_ holds the chunk of the queue's front with the timestamp copyTs_ (and the length copyLen_)
    size_t copyLen_ = 0;
    std::vector<int16_t> samples_;
    std::vector<uint8_t> frame_;
    int64_t frameTs_ = 0;
    bool haveFrame_ = false;  // frame_ holds the FLAC frame of the chunk with the timestamp frameTs_
};

}  // namespace mr
