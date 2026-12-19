#include <cmath>

#include "check.h"
#include "resampler.h"

namespace {

std::vector<int16_t> sine(double hz, int rate, size_t frames, double amplitude, double hzRight = -1) {
    std::vector<int16_t> s(frames * 2);
    for (size_t i = 0; i < frames; i++) {
        s[2 * i] = (int16_t)lrint(amplitude * 32767.0 * sin(2.0 * M_PI * hz * (double)i / rate));
        s[2 * i + 1] = (int16_t)lrint(amplitude * 32767.0 * sin(2.0 * M_PI * (hzRight < 0 ? hz : hzRight) * (double)i / rate));
    }
    return s;
}

/// The amplitude (relative to full scale) of a frequency in one channel of the middle half of the signal (the Goertzel algorithm).
double strength(const std::vector<int16_t>& pcm, int channel, double hz, int rate) {
    size_t frames = pcm.size() / 2;
    double w = 2.0 * M_PI * hz / rate, coeff = 2.0 * cos(w), s1 = 0, s2 = 0;
    size_t from = frames / 4, to = frames * 3 / 4;
    for (size_t i = from; i < to; i++) {
        double x = pcm[i * 2 + (size_t)channel] / 32768.0;
        double s0 = x + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return 2.0 * sqrt(power) / (double)(to - from);
}

std::vector<int16_t> run(mr::Resampler& r, const std::vector<int16_t>& in, size_t piece) {
    std::vector<int16_t> out;
    for (size_t i = 0; i < in.size() / 2; i += piece) r.process(in.data() + i * 2, std::min(piece, in.size() / 2 - i), out);
    r.finish(out);
    return out;
}
}  // namespace

TEST(resampler_the_target_is_the_rate_of_the_same_family) {
    CHECK_EQ(mr::Resampler::targetRate(44100), 44100);
    CHECK_EQ(mr::Resampler::targetRate(48000), 48000);
    CHECK_EQ(mr::Resampler::targetRate(22050), 44100);
    CHECK_EQ(mr::Resampler::targetRate(11025), 44100);
    CHECK_EQ(mr::Resampler::targetRate(88200), 44100);
    CHECK_EQ(mr::Resampler::targetRate(176400), 44100);
    CHECK_EQ(mr::Resampler::targetRate(96000), 48000);
    CHECK_EQ(mr::Resampler::targetRate(192000), 48000);
    CHECK_EQ(mr::Resampler::targetRate(32000), 48000);
    CHECK_EQ(mr::Resampler::targetRate(16000), 48000);
    CHECK_EQ(mr::Resampler::targetRate(8000), 48000);
    CHECK_EQ(mr::Resampler::targetRate(64000), 48000);
}

TEST(resampler_the_same_rate_passes_through_unchanged) {
    mr::Resampler r;
    std::string error;
    CHECK(r.init(44100, 44100, error));
    CHECK(r.passthrough());
    std::vector<int16_t> in = sine(1000, 44100, 1000, 0.5);
    CHECK(run(r, in, 77) == in);
}

TEST(resampler_a_tone_keeps_its_frequency_and_level_for_the_usual_rates) {
    struct Case {
        int from, to;
    };
    for (Case c : {Case{96000, 48000}, Case{88200, 44100}, Case{192000, 48000}, Case{176400, 44100}, Case{22050, 44100}, Case{11025, 44100}, Case{32000, 48000},
                   Case{16000, 48000}, Case{8000, 48000}, Case{64000, 48000}, Case{24000, 48000}}) {
        mr::Resampler r;
        std::string error;
        CHECK(r.init(c.from, c.to, error));
        double hz = c.from == 8000 ? 800 : 1000;
        std::vector<int16_t> out = run(r, sine(hz, c.from, (size_t)c.from / 2, 0.5, hz * 2), 1000);
        CHECK(!out.empty());
        double left = strength(out, 0, hz, c.to), right = strength(out, 1, hz * 2, c.to);
        if (!(left > 0.495 && left < 0.505 && right > 0.495 && right < 0.505)) printf("  %d -> %d: left %.4f right %.4f\n", c.from, c.to, left, right);
        CHECK(left > 0.495 && left < 0.505);   // 0.5 within 1 %
        CHECK(right > 0.495 && right < 0.505);
        CHECK(strength(out, 0, hz * 2, c.to) < 0.002);  // each channel keeps its own tone
    }
}

TEST(resampler_the_length_follows_the_ratio) {
    for (auto c : {std::pair<int, int>{96000, 48000}, std::pair<int, int>{22050, 44100}, std::pair<int, int>{32000, 48000}, std::pair<int, int>{64000, 48000}}) {
        mr::Resampler r;
        std::string error;
        CHECK(r.init(c.first, c.second, error));
        size_t inFrames = (size_t)c.first;  // one second
        std::vector<int16_t> out = run(r, sine(500, c.first, inFrames, 0.3), 4096);
        double expected = (double)c.second;
        CHECK(fabs((double)(out.size() / 2) - expected) <= 2.0);
    }
}

TEST(resampler_what_cannot_be_heard_is_not_folded_into_the_band) {
    // 30 kHz in a 96 kHz stream is above the 24 kHz that 48 kHz can carry: it must not come back as 18 kHz
    mr::Resampler r;
    std::string error;
    CHECK(r.init(96000, 48000, error));
    std::vector<int16_t> out = run(r, sine(30000, 96000, 48000, 0.8), 1000);
    CHECK(strength(out, 0, 18000, 48000) < 0.0008);  // at least 64 dB down from the 0.8 that went in
    // the same for the image when going up: 1 kHz from 22.05 kHz must not leave a copy at 21.05 kHz
    mr::Resampler up;
    CHECK(up.init(22050, 44100, error));
    std::vector<int16_t> o2 = run(up, sine(1000, 22050, 22050, 0.8), 1000);
    CHECK(strength(o2, 0, 21050, 44100) < 0.0008);
}

TEST(resampler_any_size_of_pieces_gives_the_same_samples) {
    std::vector<int16_t> in = sine(1234, 32000, 9000, 0.4, 777);
    mr::Resampler whole;
    std::string error;
    CHECK(whole.init(32000, 48000, error));
    std::vector<int16_t> reference = run(whole, in, in.size());
    CHECK(reference.size() > 1000);
    for (size_t piece : {(size_t)1, (size_t)7, (size_t)333}) {
        mr::Resampler r;
        CHECK(r.init(32000, 48000, error));
        CHECK(run(r, in, piece) == reference);
    }
}

TEST(resampler_a_constant_stays_constant_and_overshoot_is_clipped) {
    mr::Resampler r;
    std::string error;
    CHECK(r.init(96000, 48000, error));
    std::vector<int16_t> dc(2 * 4000, 10000);
    std::vector<int16_t> out = run(r, dc, 500);
    bool flat = true;
    for (size_t i = out.size() / 4; i < out.size() * 3 / 4; i++) flat = flat && abs(out[i] - 10000) <= 2;
    CHECK(flat);
    // a full scale square wave overshoots in a band limited filter: it is clamped, never wrapped
    mr::Resampler sq;
    CHECK(sq.init(44100, 48000, error));
    std::vector<int16_t> square(2 * 4000);
    for (size_t i = 0; i < 4000; i++) square[2 * i] = square[2 * i + 1] = (i / 20) % 2 ? 32767 : -32768;
    std::vector<int16_t> o2 = run(sq, square, 700);
    int peak = 0;
    for (int16_t v : o2) peak = std::max(peak, abs((int)v));
    CHECK(peak >= 32000);
    // far from an edge the output has the sign of the plateau it is in (a wrapped overshoot would have the other one)
    bool wrongSign = false;
    for (size_t k = 400; k + 400 < o2.size() / 2; k++) {
        size_t in = (size_t)lrint((double)k * 44100.0 / 48000.0);
        size_t phase = in % 20;
        if (phase < 6 || phase > 14) continue;  // near an edge
        bool high = (in / 20) % 2 != 0;
        if ((o2[2 * k] > 0) != high) wrongSign = true;
    }
    CHECK(!wrongSign);
}

TEST(resampler_refuses_a_ratio_that_needs_too_large_a_filter) {
    mr::Resampler r;
    std::string error;
    CHECK(!r.init(44101, 48000, error));
    CHECK(!error.empty());
    CHECK(r.init(37800, 48000, error));  // 80 : 63 is still fine
    mr::Resampler odd;
    CHECK(!odd.init(0, 48000, error));
}

TEST(resampler_an_empty_stream_gives_nothing_and_a_short_one_still_comes_out) {
    mr::Resampler r;
    std::string error;
    CHECK(r.init(96000, 48000, error));
    std::vector<int16_t> out;
    r.finish(out);
    CHECK(out.empty());
    mr::Resampler s;
    CHECK(s.init(96000, 48000, error));
    std::vector<int16_t> few(2 * 40, 5000);  // 40 frames: shorter than the filter
    std::vector<int16_t> o2 = run(s, few, 40);
    CHECK(o2.size() / 2 >= 19 && o2.size() / 2 <= 21);
}
