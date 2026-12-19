// The timeline of the stream on the clock of the server. The audio of a stream is cut into chunks of whole frames (20 ms); the timestamp of a chunk is
// t0 + frames * 1 s / rate, counted in frames (never from the time of arrival, so that nothing drifts); a chunk may be sent from {@code sendAhead} before its timestamp,
// not earlier, so that the buffers of the players are not filled faster than the music plays. Plain C++.
#pragma once
#include <cstdint>

namespace mr {

class Timeline {
public:
    /// The first frame plays at {@code nowMicros + leadMicros}.
    void start(int64_t nowMicros, int64_t leadMicros, int sampleRate) {
        t0_ = nowMicros + leadMicros;
        rate_ = sampleRate > 0 ? sampleRate : 48000;
    }
    int64_t timestampOfFrame(uint64_t frame) const { return t0_ + (int64_t)((frame * 1000000ULL) / (uint64_t)rate_); }
    int rate() const { return rate_; }
    int64_t t0() const { return t0_; }

private:
    int64_t t0_ = 0;
    int rate_ = 48000;
};

class Pacer {
public:
    void start(int64_t nowMicros, int64_t leadMicros, int sampleRate, int chunkMs, int64_t sendAheadMicros) {
        rate_ = sampleRate > 0 ? sampleRate : 48000;
        chunkFrames_ = (uint32_t)((uint64_t)rate_ * (uint64_t)(chunkMs > 0 ? chunkMs : 20) / 1000);
        sendAhead_ = sendAheadMicros < 0 ? 0 : sendAheadMicros;
        restart(nowMicros, leadMicros);
    }
    /// A new timeline from now (after a stall of the producer or a seek); the count of chunks starts again.
    void restart(int64_t nowMicros, int64_t leadMicros) {
        timeline_.start(nowMicros, leadMicros, rate_);
        issued_ = 0;
    }

    uint32_t chunkFrames() const { return chunkFrames_; }
    uint64_t chunksIssued() const { return issued_; }
    /// The timestamp of the next chunk.
    int64_t nextTimestamp() const { return timeline_.timestampOfFrame(issued_ * chunkFrames_); }
    /// The next chunk may be sent: its timestamp is not further ahead than {@code sendAhead}.
    bool due(int64_t nowMicros) const { return nextTimestamp() - sendAhead_ <= nowMicros; }
    /// The next chunk was sent.
    void advance() { issued_++; }
    /// Less than {@code minLeadMicros} is left before the next chunk plays: the players can not play it in time.
    bool tooLate(int64_t nowMicros, int64_t minLeadMicros) const { return nextTimestamp() - nowMicros < minLeadMicros; }

private:
    Timeline timeline_;
    int rate_ = 48000;
    uint32_t chunkFrames_ = 960;
    int64_t sendAhead_ = 0;
    uint64_t issued_ = 0;
};

}  // namespace mr
