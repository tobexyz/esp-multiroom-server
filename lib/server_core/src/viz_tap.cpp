#include "viz_tap.h"

#include <algorithm>
#include <cstring>

namespace mr {

namespace {
struct Hold {
    explicit Hold(FeedLock& l) : lock(l) { lock.lock(); }
    ~Hold() { lock.unlock(); }
    FeedLock& lock;
};
}  // namespace

void VizTap::add(sp::VizFeed* feed) {
    Hold g(lock_);
    if (std::find(feeds_.begin(), feeds_.end(), feed) == feeds_.end()) feeds_.push_back(feed);
}

void VizTap::remove(sp::VizFeed* feed) {
    Hold g(lock_);
    feeds_.erase(std::remove(feeds_.begin(), feeds_.end(), feed), feeds_.end());
}

void VizTap::enableQueue(size_t slots) {
    Hold g(lock_);
    queued_ = slots > 0;
    slots_.assign(slots, Slot());
    // a little more than a chunk of 20 ms (3840 bytes): on the device a block of more than 4096 bytes goes to the PSRAM
    for (Slot& s : slots_) s.data.reserve(4100);
    work_.reserve(4100);
    head_ = count_ = 0;
    gap_ = true;
    epoch_++;
}

void VizTap::clearQueue() {
    head_ = count_ = 0;
    gap_ = true;
    epoch_++;  // what the worker has taken already belongs to the stream that is over
}

bool VizTap::onStart(const sp::PcmFormat& format) {
    Hold g(lock_);
    formatOk_ = format.bitDepth == 16 && format.channels == 2 && format.sampleRate >= 8000;
    rate_ = format.sampleRate;
    if (queued_) {
        clearQueue();
    } else {
        prepared_ = false;
        hasLast_ = false;
    }
    playing_ = true;
    return true;  // always: the group plays also when there is nothing to analyse
}

void VizTap::onClear() {
    Hold g(lock_);
    playing_ = false;
    if (queued_) clearQueue();
    else hasLast_ = false;
}

void VizTap::onEnd() {
    Hold g(lock_);
    playing_ = false;
    if (queued_) clearQueue();
    else hasLast_ = false;
}

/// Makes the analyzer for the rate of the stream, with memory from the owner. @return false if there is none
bool VizTap::prepare(int rate) {
    size_t need = sp::VizAnalyzer::workBytes(rate);
    if (area_ == nullptr || areaBytes_ < need) {
        void* p = memory_.get(need);
        if (p == nullptr) return false;
        area_ = p;
        areaBytes_ = need;
    }
    if (!analyzer_.init(rate, area_, areaBytes_)) return false;
    prepared_ = true;
    return true;
}

bool VizTap::analyse(int64_t timestampMicros, int rate, const uint8_t* pcm, size_t len, const std::vector<sp::VizFeed*>& feeds) {
    if (!prepared_ && !prepare(rate)) return false;
    int frames = (int)(len / 4);
    if (hasLast_ && std::llabs(timestampMicros - expected_) > kJumpToleranceMicros) {
        analyzer_.reset();
        for (sp::VizFeed* f : feeds) f->audioJumped();
    } else if (!hasLast_) {
        analyzer_.reset();  // nothing was heard of the audio before this chunk
    }
    expected_ = timestampMicros + (int64_t)frames * 1000000 / rate;
    hasLast_ = true;
    samples_.resize((size_t)frames * 2);
    memcpy(samples_.data(), pcm, samples_.size() * sizeof(int16_t));
    analyzer_.feed(timestampMicros, samples_.data(), frames);
    analysed_++;
    for (sp::VizFeed* f : feeds) {
        if (f->wantsFrames()) f->frames(analyzer_);
    }
    return true;
}

void VizTap::onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) {
    Hold g(lock_);
    if (!formatOk_ || len < 4) return;
    bool wanted = false;
    for (sp::VizFeed* f : feeds_) wanted = wanted || f->wantsFrames();
    if (queued_) {
        if (!wanted) {
            gap_ = true;  // the audio goes by unanalysed: the next chunk that is queued starts the history again
            return;
        }
        size_t n = slots_.size();
        if (count_ == n) {  // the worker is behind: the oldest chunk goes, and the one that is the oldest now follows a hole: the history starts there
            head_ = (head_ + 1) % n;
            count_--;
            dropped_++;
            if (count_ > 0) slots_[head_].afterGap = true;
            else gap_ = true;
        }
        Slot& slot = slots_[(head_ + count_) % n];
        slot.ts = timestampMicros;
        slot.rate = rate_;
        slot.epoch = epoch_;
        slot.afterGap = gap_;
        gap_ = false;
        slot.data.assign(pcm, pcm + len);
        count_++;
        return;
    }
    if (!wanted) {
        hasLast_ = false;  // the audio goes by unanalysed: the next chunk that is analysed starts the history again
        return;
    }
    if (!analyse(timestampMicros, rate_, pcm, len, feeds_)) formatOk_ = false;  // no memory: no frames for this stream, the audio plays on
}

bool VizTap::pump() {
    int64_t ts = 0;
    int rate = 0;
    uint32_t epoch = 0;
    bool gap = false;
    {
        Hold g(lock_);
        if (!queued_ || count_ == 0) return false;
        Slot& s = slots_[head_];
        ts = s.ts;
        rate = s.rate;
        epoch = s.epoch;
        gap = s.afterGap;
        std::swap(work_, s.data);  // no copy: the slot gets the buffer of the chunk before
        head_ = (head_ + 1) % slots_.size();
        count_--;
        workFeeds_ = feeds_;
    }
    if (epoch != seenEpoch_) {  // a new stream: the analysis starts from nothing, for the rate of that stream
        seenEpoch_ = epoch;
        prepared_ = false;
        hasLast_ = false;
    }
    if (gap) hasLast_ = false;
    if (!analyse(ts, rate, work_.data(), work_.size(), workFeeds_)) {
        Hold g(lock_);
        formatOk_ = false;  // no memory: no frames for this stream, the audio plays on
    }
    return true;
}

}  // namespace mr
