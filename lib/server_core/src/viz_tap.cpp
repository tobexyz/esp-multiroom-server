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

bool VizTap::onStart(const sp::PcmFormat& format) {
    Hold g(lock_);
    formatOk_ = format.bitDepth == 16 && format.channels == 2 && format.sampleRate >= 8000;
    rate_ = format.sampleRate;
    prepared_ = false;
    hasLast_ = false;
    playing_ = true;
    return true;  // always: the group plays also when there is nothing to analyse
}

void VizTap::onClear() {
    Hold g(lock_);
    playing_ = false;
    hasLast_ = false;
}

void VizTap::onEnd() {
    Hold g(lock_);
    playing_ = false;
    hasLast_ = false;
}

/// Makes the analyzer for the rate of the stream, with memory from the owner. @return false if there is none
bool VizTap::prepare() {
    size_t need = sp::VizAnalyzer::workBytes(rate_);
    if (area_ == nullptr || areaBytes_ < need) {
        void* p = memory_.get(need);
        if (p == nullptr) return false;
        area_ = p;
        areaBytes_ = need;
    }
    if (!analyzer_.init(rate_, area_, areaBytes_)) return false;
    prepared_ = true;
    return true;
}

void VizTap::onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) {
    Hold g(lock_);
    if (!formatOk_ || len < 4) return;
    bool wanted = false;
    for (sp::VizFeed* f : feeds_) wanted = wanted || f->wantsFrames();
    if (!wanted) {
        hasLast_ = false;  // the audio goes by unanalysed: the next chunk that is analysed starts the history again
        return;
    }
    if (!prepared_ && !prepare()) {
        formatOk_ = false;  // no memory: no frames for this stream, the audio plays on
        return;
    }
    int frames = (int)(len / 4);
    if (hasLast_ && std::llabs(timestampMicros - expected_) > kJumpToleranceMicros) {
        analyzer_.reset();
        for (sp::VizFeed* f : feeds_) f->audioJumped();
    } else if (!hasLast_) {
        analyzer_.reset();  // nothing was heard of the audio before this chunk
    }
    expected_ = timestampMicros + (int64_t)frames * 1000000 / rate_;
    hasLast_ = true;
    samples_.resize((size_t)frames * 2);
    memcpy(samples_.data(), pcm, samples_.size() * sizeof(int16_t));
    analyzer_.feed(timestampMicros, samples_.data(), frames);
    analysed_++;
    for (sp::VizFeed* f : feeds_) {
        if (f->wantsFrames()) f->frames(analyzer_);
    }
}

}  // namespace mr
