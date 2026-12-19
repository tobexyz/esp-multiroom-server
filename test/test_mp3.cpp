#include <cmath>
#include <fstream>
#include <sstream>

#include "check.h"
#include "input.h"
#include "mp3_decoder.h"

namespace {

std::string readFile(const char* name) {
    std::ifstream in(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string decode(const std::string& mp3, size_t step, mr::Mp3Decoder& d) {
    std::string pcm;
    for (size_t i = 0; i < mp3.size(); i += step) {
        d.feed((const uint8_t*)mp3.data() + i, std::min(step, mp3.size() - i), [&](const uint8_t* p, size_t n) { pcm.append((const char*)p, n); });
    }
    return pcm;
}

/// The strength of a frequency in one channel of interleaved stereo 16 bit PCM (the Goertzel algorithm), relative to the full scale.
double strength(const std::string& pcm, int channel, double hz, int rate) {
    size_t frames = pcm.size() / 4;
    const int16_t* s = (const int16_t*)pcm.data();
    double w = 2.0 * M_PI * hz / rate, coeff = 2.0 * cos(w), s1 = 0, s2 = 0;
    // the first frames are the start of the encoder (a few hundred samples of ramp up): the middle of the tone is looked at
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

TEST(mp3_stereo_is_decoded_with_each_channel_its_own_tone) {
    mr::Mp3Decoder d;
    std::string pcm = decode(readFile("tone_44100_stereo.mp3"), 1000, d);
    CHECK(d.formatKnown());
    CHECK_EQ(d.sampleRate(), 44100);
    CHECK_EQ(d.channels(), 2);
    CHECK(pcm.size() >= 44100 * 4 * 2 / 5);  // most of the 0.6 s (the last 3 KB wait for a next frame that never comes)
    CHECK_EQ(pcm.size() % (1152 * 4), (size_t)0);  // whole frames of 1152 samples
    CHECK(strength(pcm, 0, 1000, 44100) > 0.08);   // the sine of ffmpeg has the amplitude 0.125
    CHECK(strength(pcm, 0, 2000, 44100) < 0.01);
    CHECK(strength(pcm, 1, 2000, 44100) > 0.08);
    CHECK(strength(pcm, 1, 1000, 44100) < 0.01);
}

TEST(mp3_gives_the_same_audio_whatever_the_size_of_the_pieces) {
    std::string mp3 = readFile("tone_44100_stereo.mp3");
    mr::Mp3Decoder whole;
    std::string reference = decode(mp3, mp3.size(), whole);
    CHECK(!reference.empty());
    for (size_t step : {(size_t)1, (size_t)7, (size_t)417, (size_t)4096}) {
        mr::Mp3Decoder d;
        CHECK(decode(mp3, step, d) == reference);
    }
}

TEST(mp3_mono_becomes_stereo_with_the_same_signal_in_both_channels) {
    mr::Mp3Decoder d;
    std::string pcm = decode(readFile("tone_48000_mono.mp3"), 500, d);
    CHECK_EQ(d.sampleRate(), 48000);
    CHECK_EQ(d.channels(), 1);  // what the stream has; the output is stereo
    CHECK(pcm.size() > 4 * 1152 * 4);
    const int16_t* s = (const int16_t*)pcm.data();
    bool same = true;
    for (size_t i = 0; i < pcm.size() / 4; i++) same = same && s[2 * i] == s[2 * i + 1];
    CHECK(same);
    CHECK(strength(pcm, 0, 1000, 48000) > 0.08);
}

TEST(mp3_skips_an_id3_tag_and_junk_before_the_first_frame) {
    mr::Mp3Decoder plain, tagged, junked;
    std::string reference = decode(readFile("tone_44100_stereo.mp3"), 700, plain);
    std::string withTag = decode(readFile("tone_44100_stereo_id3.mp3"), 700, tagged);
    CHECK(withTag.size() >= reference.size());
    CHECK(withTag.compare(0, reference.size(), reference) == 0);  // the ID3v1 tag at the end may add nothing; the audio is the same
    std::string junk(300, '\x55');
    std::string after = decode(junk + readFile("tone_44100_stereo.mp3"), 333, junked);
    CHECK(after.size() + 1152 * 4 * 2 >= reference.size());  // at worst the first frames are lost while it syncs
}

TEST(mp3_garbage_gives_no_audio_and_no_crash) {
    mr::Mp3Decoder d;
    std::string noise(50000, 0);
    uint32_t x = 12345;
    for (char& c : noise) {
        x = x * 1664525 + 1013904223;
        c = (char)(x >> 24);
    }
    std::string pcm = decode(noise, 1000, d);
    CHECK(pcm.size() < 4 * 1152 * 3);  // random bytes may look like a frame now and then, never like a stream
}

TEST(input_plays_an_mp3_stream_from_the_content_type) {
    std::string mp3 = readFile("tone_44100_stereo.mp3");
    std::string audio;
    mr::InputPipeline p;
    p.setSink([&](const uint8_t* d, size_t n) { audio.append((const char*)d, n); });
    std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\nicy-name: Test Radio\r\n\r\n" + mp3;
    for (size_t i = 0; i < wire.size(); i += 300) p.feed((const uint8_t*)wire.data() + i, std::min((size_t)300, wire.size() - i));
    CHECK(p.ok());
    CHECK(p.formatKnown());
    CHECK_EQ(p.format().sampleRate, 44100);
    CHECK_EQ(p.format().channels, 2);
    CHECK(audio.size() >= 44100 * 4 * 2 / 5);
    CHECK_EQ(p.stationName(), std::string("Test Radio"));
}

TEST(input_recognises_mp3_by_its_start_and_refuses_rates_it_can_not_play) {
    {
        std::string audio;
        mr::InputPipeline p;
        p.setSink([&](const uint8_t* d, size_t n) { audio.append((const char*)d, n); });
        std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n\r\n" + readFile("tone_44100_stereo_id3.mp3");
        p.feed((const uint8_t*)wire.data(), wire.size());
        CHECK(p.ok());
        CHECK(!audio.empty());
    }
    {
        mr::InputPipeline p;
        p.setSink([](const uint8_t*, size_t) {});
        std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\n\r\n" + readFile("tone_22050_mono.mp3");
        p.feed((const uint8_t*)wire.data(), wire.size());
        CHECK(p.ok());  // 22.05 kHz is converted to 44.1 kHz
        CHECK_EQ(p.format().sampleRate, 44100);
    }
}
