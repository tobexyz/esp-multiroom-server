// Sample rate conversion of stereo 16 bit PCM by a rational factor L/M with a polyphase filter (a Kaiser windowed sinc, about 11 zero crossings on each side, 90 dB down in
// the stop band). The players of the group take 44.1 and 48 kHz: other rates are converted to the one of the same family (22.05, 88.2 and 176.4 kHz to 44.1; 8, 16, 32, 64,
// 96 and 192 kHz and every other rate to 48). The output does not depend on the size of the pieces the input comes in. Plain C++, no state but the buffers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mr {

class Resampler {
public:
    /// The rate of the group a stream of {@code inRate} is converted to.
    static int targetRate(int inRate);

    /// @return false with the reason in {@code error} if a rate is not usable or the ratio needs too large a filter (such as 44101 to 48000)
    bool init(int inRate, int outRate, std::string& error);
    bool passthrough() const { return passthrough_; }

    /// Appends the converted frames of {@code frames} input frames (interleaved left, right) to {@code out}.
    void process(const int16_t* in, size_t frames, std::vector<int16_t>& out);
    /// The end of the stream: the frames that wait for input that does not come (the filter looks ahead) are appended.
    void finish(std::vector<int16_t>& out);

private:
    void produce(std::vector<int16_t>& out, bool flush);

    bool passthrough_ = true;
    int l_ = 1, m_ = 1;
    int half_ = 0;                // taps on each side of the centre (A)
    std::vector<float> coef_;     // [phase][2 * half_ + 1]
    std::vector<float> buf_;      // interleaved stereo, from frame base_ on
    int64_t base_ = 0;            // the index of the first frame in buf_
    int64_t total_ = 0;           // input frames received
    int64_t produced_ = 0;        // output frames made
};

}  // namespace mr
