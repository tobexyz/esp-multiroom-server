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

    // ChunkMember: called from the task of the engine
    bool onStart(const sp::PcmFormat& format) override;
    void onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) override;
    void onClear() override;
    void onEnd() override;

private:
    bool prepare();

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
    uint32_t analysed_ = 0;
    std::vector<int16_t> samples_;
};

}  // namespace mr
