// The heart of the server: PCM from the ring becomes chunks of 20 ms with timestamps on the clock of the server, handed to every member of the group (a player over
// the network, the speaker of this device) when they are due. It buffers before it starts, and when the producer is too slow for the timeline it clears the members
// and buffers again. Plain C++: the owner calls tick() with the time now.
#pragma once
#include <cstdint>
#include <vector>

#include "byte_ring.h"
#include "role_player.h"
#include "timeline.h"

namespace mr {

/// A receiver of the stream: a link to a player, or the local output.
class ChunkMember {
public:
    virtual ~ChunkMember() {}
    /// A stream starts. @return false: this member can not take the format (it gets no chunks until the next start)
    virtual bool onStart(const sp::PcmFormat& format) = 0;
    /// One chunk of whole frames whose first frame plays at {@code timestampMicros}.
    virtual void onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) = 0;
    /// What was sent and has not played is dropped (the timeline starts again).
    virtual void onClear() = 0;
    /// The stream ended.
    virtual void onEnd() = 0;
};

class StreamEngine {
public:
    struct Config {
        int64_t leadMicros = 500000;       // from the start to the first sound
        int64_t sendAheadMicros = 300000;  // a chunk goes out at most this long before it plays
        int64_t minLeadMicros = 100000;    // less than this before the next chunk plays: the producer is too late
        int chunkMs = 20;
        int prefillMs = 250;               // audio in the ring before a stream starts
    };

    StreamEngine(ByteRing& ring, const Config& config) : ring_(ring), cfg_(config) {}

    void addMember(ChunkMember* member) { members_.push_back(Slot{member, false}); }
    void removeMember(ChunkMember* member);
    /// A member that was added after the stream started takes part from now on: it gets the start (with the format that runs) and the chunks that follow, on the
    /// same timeline as the others. Nothing happens if no stream runs (the member starts with the next one).
    void joinMember(ChunkMember* member);

    /// The format of the audio that the ring holds. A different one ends the running stream and drops what is in the ring.
    void setFormat(const sp::PcmFormat& format);
    /// Ends the stream, drops the audio in the ring.
    void stop();
    /// Call every few milliseconds.
    void tick(int64_t nowMicros);

    bool running() const { return running_; }
    uint64_t chunksSent() const { return sent_; }
    uint32_t stalls() const { return stalls_; }

private:
    struct Slot {
        ChunkMember* member;
        bool active;
    };
    void startStream(int64_t now);
    size_t chunkBytes() const { return (size_t)pacer_.chunkFrames() * (size_t)format_.frameBytes(); }

    ByteRing& ring_;
    Config cfg_;
    std::vector<Slot> members_;
    sp::PcmFormat format_;
    bool hasFormat_ = false;
    bool running_ = false;
    Pacer pacer_;
    std::vector<uint8_t> chunk_;
    uint64_t sent_ = 0;
    uint32_t stalls_ = 0;
};

}  // namespace mr
