#include <cmath>
#include <fstream>
#include <sstream>

#include "check.h"
#include "input.h"

namespace {

std::string readFile(const char* name) {
    std::ifstream in(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct Result {
    std::string pcm;
    std::string error;
    bool known = false;
    int rate = 0;
};

/// A FLAC file as the body of an HTTP answer with the content type, fed in pieces of {@code step} bytes.
Result run(const std::string& body, size_t step, const char* contentType = "audio/flac", bool finish = true) {
    Result r;
    mr::InputPipeline p;
    p.setSink([&](const uint8_t* d, size_t n) { r.pcm.append((const char*)d, n); });
    std::string head = std::string("HTTP/1.1 200 OK\r\n") + (contentType[0] ? std::string("Content-Type: ") + contentType + "\r\n" : "") + "\r\n";
    std::string all = head + body;
    for (size_t i = 0; i < all.size(); i += step) p.feed((const uint8_t*)all.data() + i, std::min(step, all.size() - i));
    if (finish) p.finish();
    r.error = p.error();
    r.known = p.formatKnown();
    r.rate = p.format().sampleRate;
    return r;
}

double strength(const std::string& pcm, int channel, double hz, int rate) {
    size_t frames = pcm.size() / 4;
    const int16_t* s = (const int16_t*)pcm.data();
    double w = 2.0 * M_PI * hz / rate, coeff = 2.0 * cos(w), s1 = 0, s2 = 0;
    size_t from = frames / 4, to = frames * 3 / 4;
    for (size_t i = from; i < to; i++) {
        double x = s[i * 2 + channel] / 32768.0;
        double s0 = x + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return 2.0 * sqrt(power) / (double)(to - from);
}
}  // namespace

TEST(flac_stereo_is_decoded_with_each_channel_its_own_tone) {
    Result r = run(readFile("tone_44100_stereo.flac"), 1000);
    CHECK(r.error.empty());
    CHECK(r.known);
    CHECK_EQ(r.rate, 44100);
    CHECK_EQ(r.pcm.size(), (size_t)26460 * 4);  // 0.6 s: nothing lost, the last frame included
    CHECK(strength(r.pcm, 0, 1000, 44100) > 0.08);
    CHECK(strength(r.pcm, 0, 2000, 44100) < 0.01);
    CHECK(strength(r.pcm, 1, 2000, 44100) > 0.08);
    CHECK(strength(r.pcm, 1, 1000, 44100) < 0.01);
}

TEST(flac_gives_the_same_audio_whatever_the_size_of_the_pieces) {
    std::string flac = readFile("tone_44100_stereo.flac");
    Result reference = run(flac, flac.size() + 100);
    CHECK_EQ(reference.pcm.size(), (size_t)26460 * 4);
    for (size_t step : {(size_t)1, (size_t)7, (size_t)417, (size_t)4096}) {
        Result r = run(flac, step);
        CHECK(r.error.empty());
        CHECK(r.pcm == reference.pcm);
    }
}

TEST(flac_mono_becomes_stereo) {
    Result r = run(readFile("tone_48000_mono.flac"), 500);
    CHECK(r.error.empty());
    CHECK_EQ(r.rate, 48000);
    CHECK_EQ(r.pcm.size(), (size_t)28800 * 4);
    const int16_t* s = (const int16_t*)r.pcm.data();
    bool same = true;
    for (size_t i = 0; i < r.pcm.size() / 4; i++) same = same && s[2 * i] == s[2 * i + 1];
    CHECK(same);
    CHECK(strength(r.pcm, 0, 1000, 48000) > 0.08);
}

TEST(flac_is_recognised_by_its_first_bytes_when_the_type_says_nothing) {
    Result r = run(readFile("tone_44100_stereo.flac"), 777, "application/octet-stream");
    CHECK(r.error.empty());
    CHECK_EQ(r.pcm.size(), (size_t)26460 * 4);
    Result r2 = run(readFile("tone_44100_stereo.flac"), 777, "");
    CHECK_EQ(r2.pcm.size(), (size_t)26460 * 4);
}

TEST(flac_other_rates_are_converted_and_a_deeper_file_is_played_as_16_bit) {
    Result low = run(readFile("tone_22050_stereo.flac"), 1000);
    CHECK(low.error.empty());
    CHECK_EQ(low.rate, 44100);
    CHECK(std::abs((long)(low.pcm.size() / 4) - 26460) <= 3);  // 0.6 s
    CHECK(strength(low.pcm, 0, 1000, 44100) > 0.08);
    Result deep = run(readFile("tone_44100_24bit.flac"), 1000);
    CHECK(deep.error.empty());
    CHECK_EQ(deep.rate, 44100);
    CHECK_EQ(deep.pcm.size(), (size_t)17640 * 4);  // 0.4 s
    CHECK(strength(deep.pcm, 0, 1000, 44100) > 0.08);
}

TEST(flac_skips_an_id3_tag_in_front) {
    std::string tag = "ID3";
    tag += std::string("\x03\x00\x00", 3);
    tag += std::string("\x00\x00\x00\x0A", 4);  // 10 bytes of tag data (synchsafe)
    tag += std::string(10, '\x00');
    Result r = run(tag + readFile("tone_44100_stereo.flac"), 500);
    CHECK(r.error.empty());
    CHECK_EQ(r.pcm.size(), (size_t)26460 * 4);
}

TEST(flac_a_damaged_frame_is_skipped_and_the_rest_plays) {
    std::string flac = readFile("tone_44100_stereo.flac");
    Result reference = run(flac, 4096);
    flac[flac.size() / 2] ^= 0x55;  // one byte in the middle of a frame: its CRC fails
    Result r = run(flac, 4096);
    CHECK(r.error.empty());
    CHECK(r.pcm.size() < reference.pcm.size());           // that frame is gone
    CHECK(r.pcm.size() > reference.pcm.size() / 2);       // the others are not
}

TEST(flac_the_audio_of_a_frame_comes_out_when_the_next_one_starts_not_at_the_end_of_the_file) {
    std::string flac = readFile("tone_44100_stereo.flac");
    Result r = run(flac, 1000, "audio/flac", false);  // no finish(): the last frame is still waiting
    CHECK(r.pcm.size() > 0);
    CHECK(r.pcm.size() < (size_t)26460 * 4);
}
