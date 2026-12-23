// The tap between the stream engine and the visualizer connections: a member of the group that has no player behind it. It takes the chunks that the engine hands
// out, and only while at least one connection wants frames (a display asked for something and the group plays) it gives them to the analyzer and every such
// connection (sp::VizFeed) makes its frames from the result. It notices a jump in the audio (a chunk that does not follow the one before: a seek, a restarted timeline)
// and tells the connections, and it tells them whether the group plays. The memory of the analysis (about 50 KB) comes from the owner (on the device: PSRAM) and is asked
// for when the first frames are wanted, not before.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

#include "player_feed.h"
#include "stream_engine.h"
#include "viz_analyzer.h"
#include "viz_feed.h"

namespace mr {

// Two ways to run: inline (the default: onChunk analyses the chunk and makes the frames, under the lock, in the task of the engine) and queued (enableQueue: onChunk only copies
// the chunk into a queue and a worker, a task of a low priority that calls pump() in a loop, does the rest without holding the lock). The analysis takes a large part of a core
// on the device and must not take the time of the audio: queued, a busy device delays the displays, not the stream; a worker that is too far behind loses the oldest chunks
// (the history starts again, no clear is sent).

/// Where the memory of the analysis comes from.
class VizMemory {
public:
    virtual ~VizMemory() {}
    /// At least {@code bytes}, aligned for floats, valid until the next call or until the owner is gone, in place of the area of an earlier call. nullptr: there is none.
    virtual void* get(size_t bytes) = 0;
};

class VizTap : public ChunkMember {
public:
    /// A chunk this far from where the last one ended (microseconds) is a jump; the chunks of a stream are exact.
    static const int64_t kJumpToleranceMicros = 2000;

    VizTap(FeedLock& lock, VizMemory& memory) : lock_(lock), memory_(memory) {}

    /// The connections that want frames. Adding one that is there, or removing one that is not, does nothing.
    void add(sp::VizFeed* feed);
    void remove(sp::VizFeed* feed);

    /// A stream runs (the group plays). Safe to ask from any task.
    bool playing() const { return playing_; }
    /// The chunks that were analysed (tests, the stream report).
    uint32_t analysed() const { return analysed_; }

    /// Switches to the queued mode with {@code slots} chunks of room. Call before the first stream, from one task.
    void enableQueue(size_t slots);
    /// Queued mode: analyses the oldest chunk in the queue and sends the frames, without the lock. @return false if the queue was empty. Call from the worker only.
    bool pump();
    /// Chunks thrown away because the worker was behind (queued mode).
    uint32_t dropped() const { return dropped_; }

    // ChunkMember: called from the task of the engine
    bool onStart(const sp::PcmFormat& format) override;
    void onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) override;
    void onClear() override;
    void onEnd() override;

private:
    struct Slot {
        int64_t ts = 0;
        int rate = 0;
        uint32_t epoch = 0;
        bool afterGap = true;  // the chunk before this one was not queued (nobody wanted frames, or it was dropped): the history starts here
        std::vector<uint8_t> data;
    };
    bool prepare(int rate);
    /// The analysis and the frames of one chunk (the worker, or onChunk when inline). @return false if there is no memory for the analysis
    bool analyse(int64_t timestampMicros, int rate, const uint8_t* pcm, size_t len, const std::vector<sp::VizFeed*>& feeds);
    void clearQueue();  // under the lock

    FeedLock& lock_;
    VizMemory& memory_;
    std::vector<sp::VizFeed*> feeds_;
    sp::VizAnalyzer analyzer_;
    size_t areaBytes_ = 0;
    void* area_ = nullptr;
    int rate_ = 0;
    bool formatOk_ = false;
    bool prepared_ = false;  // the analyzer is made for the rate of the stream that runs
    bool hasLast_ = false;
    int64_t expected_ = 0;
    std::atomic<bool> playing_{false};
    std::atomic<uint32_t> analysed_{0};
    std::vector<int16_t> samples_;
    // queued mode (guarded by the lock, except what is said to belong to the worker)
    bool queued_ = false;
    std::vector<Slot> slots_;
    size_t head_ = 0, count_ = 0;
    uint32_t epoch_ = 0;
    bool gap_ = true;
    std::atomic<uint32_t> dropped_{0};
    std::vector<uint8_t> work_;               // worker: the chunk that is analysed
    std::vector<sp::VizFeed*> workFeeds_;     // worker: the connections of that moment
    uint32_t seenEpoch_ = 0;                  // worker
};

}  // namespace mr
