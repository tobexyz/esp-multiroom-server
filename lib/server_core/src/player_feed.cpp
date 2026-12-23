#include "player_feed.h"

#include <cstring>

namespace mr {

namespace {
struct Hold {
    explicit Hold(FeedLock& l) : lock(l) { lock.lock(); }
    ~Hold() { lock.unlock(); }
    FeedLock& lock;
};
}  // namespace

std::string chooseCodec(const std::vector<sp::OfferedFormat>& offers, const sp::PcmFormat& format, bool flacAllowed) {
    bool flacOk = flacAllowed && format.bitDepth == 16 && (format.channels == 1 || format.channels == 2);
    for (const sp::OfferedFormat& o : offers) {
        if (!(o.format == format)) continue;
        if (o.codec == "pcm") return "pcm";
        if (o.codec == "flac" && flacOk) return "flac";
    }
    return "";
}

void PlayerFeed::setReady(bool ready) {
    Hold g(lock_);
    if (ready && !ready_) delayDirty_ = delay_ >= 0;  // a new connection: the delay of the operator goes out again
    ready_ = ready;
}

void PlayerFeed::setFlac(bool allowed) {
    Hold g(lock_);
    flacAllowed_ = allowed;
}

void PlayerFeed::setDelay(int ms) {
    Hold g(lock_);
    delay_ = ms < 0 ? -1 : ms > 5000 ? 5000 : ms;
    delayDirty_ = delay_ >= 0;
}

void PlayerFeed::connectionEnded() {
    Hold g(lock_);
    ready_ = false;
    codec_.clear();
    queue_.clear();
    haveCopy_ = false;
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
    s.codec = codec_;
    s.encoded = encoded_;
    s.copies = copies_;
    s.copyMicros = copyUs_;
    s.encodeMicros = encodeUs_;
    return s;
}

bool PlayerFeed::beginStream(sp::ServerSession& session, const sp::PcmFormat& format) {
    bool allowed;
    {
        Hold g(lock_);
        allowed = flacAllowed_;
    }
    flacStream_ = false;
    haveFrame_ = false;
    haveCopy_ = false;
    if (chooseCodec(session.client().formats, format, allowed) == "flac") {
        sp::OfferedFormat flac{"flac", format};
        // a block is at most what a slot of the queue holds
        size_t frames = queue_.slotBytes() / (size_t)format.frameBytes();
        int maxBlock = frames < (size_t)sp::FlacEncoder::kMinBlockSize ? sp::FlacEncoder::kMinBlockSize
                       : frames > (size_t)sp::FlacEncoder::kMaxBlockSize ? sp::FlacEncoder::kMaxBlockSize : (int)frames;
        if (!encoder_) encoder_.reset(new sp::FlacEncoder());
        samples_.reserve(kBulkBytes / 2);
        frame_.reserve(kBulkBytes);
        if (encoder_->init(format.sampleRate, format.channels, maxBlock) && session.startStream(flac, encoder_->header())) {
            flacStream_ = true;
            Hold g(lock_);
            codec_ = "flac";
            return true;
        }
    }
    bool ok = session.startStream(sp::OfferedFormat{"pcm", format});
    Hold g(lock_);
    codec_ = ok ? "pcm" : "";
    return ok;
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
        flacStream_ = false;
    }
    if (start) {
        bool ok = beginStream(session, format);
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
    if (joined && !start) beginStream(session, format);

    // the chunks: only those that can still be played
    for (int i = 0; i < 8; i++) {
        int64_t ts = 0;
        std::vector<uint8_t>& copy = copy_;
        {
            Hold g(lock_);
            const ChunkQueue::Item* item = queue_.front();
            if (item == nullptr) break;
            ts = item->timestamp;
            if (!haveCopy_ || copyTs_ != ts || copyLen_ != item->length) {  // the chunk that waited for room in the player's buffer is still in copy_: not copied again at every step
                int64_t t0 = timer_ != nullptr ? timer_() : 0;
                copy.assign(item->data, item->data + item->length);
                if (timer_ != nullptr) copyUs_ += (uint64_t)(timer_() - t0);
                copyTs_ = ts;
                copyLen_ = item->length;
                haveCopy_ = true;
                copies_++;
            }
        }
        if (!session.streaming() || ts <= nowMicros) {  // too late to play
            Hold g(lock_);
            queue_.pop();
            haveCopy_ = false;
            if (session.streaming()) late_++;
            continue;
        }
        const uint8_t* payload = copy.data();
        size_t payloadLen = copy.size();
        if (flacStream_) {
            // a chunk that the player's buffer did not take yet keeps its frame (and its number) for the next step
            if (!haveFrame_ || frameTs_ != ts) {
                size_t frameBytes = (size_t)format.frameBytes();
                int64_t t0 = timer_ != nullptr ? timer_() : 0;
                samples_.resize(copy.size() / 2);
                memcpy(samples_.data(), copy.data(), samples_.size() * 2);
                frame_.clear();
                bool encoded = copy.size() % frameBytes == 0 && encoder_->encode(samples_.data(), (int)(copy.size() / frameBytes), frame_) != 0;
                if (timer_ != nullptr) encodeUs_ += (uint64_t)(timer_() - t0);
                if (!encoded) {
                    Hold g(lock_);  // not a chunk of whole frames: it cannot be played, the next one can
                    queue_.pop();
                    haveCopy_ = false;
                    continue;
                }
                frameTs_ = ts;
                haveFrame_ = true;
                Hold g(lock_);
                encoded_++;
            }
            payload = frame_.data();
            payloadLen = frame_.size();
        }
        if (!session.sendChunk(ts, payload, payloadLen)) break;  // the player's buffer is full: again in a moment
        haveFrame_ = false;
        haveCopy_ = false;
        Hold g(lock_);
        queue_.pop();
        chunks_++;
    }
}

}  // namespace mr
