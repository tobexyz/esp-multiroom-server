#include "stream_engine.h"

namespace mr {

void StreamEngine::removeMember(ChunkMember* member) {
    for (size_t i = 0; i < members_.size(); i++) {
        if (members_[i].member == member) {
            if (running_ && members_[i].active) member->onEnd();
            members_.erase(members_.begin() + i);
            return;
        }
    }
}

void StreamEngine::joinMember(ChunkMember* member) {
    if (!running_) return;
    for (Slot& s : members_) {
        if (s.member == member && !s.active) s.active = member->onStart(format_);
    }
}

void StreamEngine::setFormat(const sp::PcmFormat& format) {
    bool changed = !hasFormat_ || !(format_ == format);
    if (changed && running_) {
        for (Slot& s : members_) {
            if (s.active) s.member->onClear();
            s.active = false;
        }
        running_ = false;
        ring_.clear();
    }
    format_ = format;
    hasFormat_ = true;
}

void StreamEngine::stop() {
    if (running_) {
        for (Slot& s : members_) {
            if (s.active) s.member->onEnd();
            s.active = false;
        }
    }
    running_ = false;
    ring_.clear();
}

void StreamEngine::startStream(int64_t now) {
    pacer_.start(now, cfg_.leadMicros, format_.sampleRate, cfg_.chunkMs, cfg_.sendAheadMicros);
    chunk_.assign(chunkBytes(), 0);
    for (Slot& s : members_) s.active = s.member->onStart(format_);
    running_ = true;
}

void StreamEngine::tick(int64_t now) {
    if (!hasFormat_) return;
    if (!running_) {
        size_t prefill = (size_t)((int64_t)format_.sampleRate * cfg_.prefillMs / 1000) * (size_t)format_.frameBytes();
        if (ring_.size() >= prefill && prefill > 0) startStream(now);
        return;
    }
    size_t need = chunkBytes();
    while (pacer_.due(now)) {
        if (ring_.size() < need) {
            if (pacer_.tooLate(now, cfg_.minLeadMicros)) {
                // the audio is not there and the next chunk can no longer be played in time: the players drop what they have, the timeline starts again
                for (Slot& s : members_) {
                    if (s.active) s.member->onClear();
                    s.active = false;
                }
                running_ = false;
                stalls_++;
            }
            return;
        }
        ring_.read(chunk_.data(), need);
        int64_t ts = pacer_.nextTimestamp();
        for (Slot& s : members_) {
            if (s.active) s.member->onChunk(ts, chunk_.data(), need);
        }
        pacer_.advance();
        sent_++;
    }
}

}  // namespace mr
