#include "player_feed.h"

namespace mr {

namespace {
struct Hold {
    explicit Hold(FeedLock& l) : lock(l) { lock.lock(); }
    ~Hold() { lock.unlock(); }
    FeedLock& lock;
};
}  // namespace

void PlayerFeed::setReady(bool ready) {
    Hold g(lock_);
    if (ready && !ready_) delayDirty_ = delay_ >= 0;  // a new connection: the delay of the operator goes out again
    ready_ = ready;
}

void PlayerFeed::setDelay(int ms) {
    Hold g(lock_);
    delay_ = ms < 0 ? -1 : ms > 5000 ? 5000 : ms;
    delayDirty_ = delay_ >= 0;
}

void PlayerFeed::connectionEnded() {
    Hold g(lock_);
    ready_ = false;
    queue_.clear();
}

bool PlayerFeed::onStart(const sp::PcmFormat& format) {
    if (!enabled_) return false;
    Hold g(lock_);
    format_ = format;
    wantStream_ = true;
    streamStart_ = true;
    cmdClear_ = false;
    error_.clear();
    queue_.clear();
    return true;
}

void PlayerFeed::onChunk(int64_t timestampMicros, const uint8_t* pcm, size_t len) {
    Hold g(lock_);
    if (!wantStream_ || !ready_) return;  // a player that is not connected yet: the chunks would be late, they are not counted as dropped
    queue_.push(timestampMicros, pcm, len);
}

void PlayerFeed::onClear() {
    Hold g(lock_);
    cmdClear_ = true;
    wantStream_ = false;
    queue_.clear();
}

void PlayerFeed::onEnd() {
    Hold g(lock_);
    cmdEnd_ = true;
    wantStream_ = false;
    queue_.clear();
}

void PlayerFeed::requestVolume(int percent) {
    Hold g(lock_);
    pendingVolume_ = percent;
}

void PlayerFeed::requestMute(bool muted) {
    Hold g(lock_);
    pendingMute_ = muted ? 1 : 0;
}

PlayerFeed::Stats PlayerFeed::stats() {
    Hold g(lock_);
    Stats s;
    s.chunks = chunks_;
    s.late = late_;
    s.dropped = queue_.dropped();
    s.error = error_;
    return s;
}

void PlayerFeed::step(sp::ServerSession& session, int64_t nowMicros) {
    // the volume and the mute that the group (a controller) asked for
    int volume = -1, mute = -1, delay = -1;
    {
        Hold g(lock_);
        volume = pendingVolume_;
        mute = pendingMute_;
        pendingVolume_ = pendingMute_ = -1;
        if (delayDirty_) delay = delay_;
        delayDirty_ = false;
    }
    if (delay >= 0) session.sendOutputDelay(delay);
    if (volume >= 0) session.sendVolume(volume);
    if (mute >= 0) session.sendMute(mute != 0);

    // the commands of the stream, in the order of the engine
    bool start = false, clear = false, end = false;
    sp::PcmFormat format;
    {
        Hold g(lock_);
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
            Hold g(lock_);
            wantStream_ = false;
            error_ = "the player does not take this format";
        }
    }
    // a player that joined while a stream runs: it starts at once and gets the chunks from now on
    bool joined = false;
    {
        Hold g(lock_);
        joined = wantStream_ && !session.streaming();
        format = format_;
    }
    if (joined && !start) session.startStream(sp::OfferedFormat{"pcm", format});

    // the chunks: only those that can still be played
    for (int i = 0; i < 8; i++) {
        int64_t ts = 0;
        std::vector<uint8_t> copy;
        {
            Hold g(lock_);
            const ChunkQueue::Item* item = queue_.front();
            if (item == nullptr) break;
            ts = item->timestamp;
            copy.assign(item->data, item->data + item->length);
        }
        if (!session.streaming() || ts <= nowMicros) {  // too late to play
            Hold g(lock_);
            queue_.pop();
            if (session.streaming()) late_++;
            continue;
        }
        if (!session.sendChunk(ts, copy.data(), copy.size())) break;  // the player's buffer is full: again in a moment
        Hold g(lock_);
        queue_.pop();
        chunks_++;
    }
}

}  // namespace mr
