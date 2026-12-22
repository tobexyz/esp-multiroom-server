#include <cmath>
#include <fstream>
#include <sstream>

#include "aac_decoder.h"
#include "check.h"
#include "input.h"

// The fixtures are ADTS streams that ffmpeg made (its native AAC encoder: LC profile). Left channel 1000 Hz, right channel 2000 Hz (the mono ones 1000 Hz).

namespace {

std::string readFile(const char* name) {
    std::ifstream in(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string decode(const std::string& aac, size_t step, mr::AacDecoder& d) {
    std::string pcm;
    for (size_t i = 0; i < aac.size(); i += step) {
        d.feed((const uint8_t*)aac.data() + i, std::min(step, aac.size() - i), [&](const uint8_t* p, size_t n) { pcm.append((const char*)p, n); });
    }
    return pcm;
}

/// The strength of a frequency in one channel of interleaved stereo 16 bit PCM (the Goertzel algorithm), relative to the full scale.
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

struct Result {
    std::string pcm;
    std::string error;
    bool known = false;
    int rate = 0;
};

/// A stream as the body of an HTTP answer with the content type, fed in pieces of {@code step} bytes.
Result run(const std::string& body, size_t step, const char* contentType = "audio/aac") {
    Result r;
    mr::InputPipeline p;
    p.setSink([&](const uint8_t* d, size_t n) { r.pcm.append((const char*)d, n); });
    std::string head = std::string("HTTP/1.1 200 OK\r\n") + (contentType[0] ? std::string("Content-Type: ") + contentType + "\r\n" : "") + "\r\n";
    std::string all = head + body;
    for (size_t i = 0; i < all.size(); i += step) p.feed((const uint8_t*)all.data() + i, std::min(step, all.size() - i));
    p.finish();
    r.error = p.error();
    r.known = p.formatKnown();
    r.rate = p.format().sampleRate;
    return r;
}

std::string id3Tag(size_t payload) {
    std::string tag = "ID3";
    tag += std::string("\x03\x00\x00", 3);
    tag += std::string("\x00\x00", 2);
    tag += (char)((payload >> 7) & 0x7F);
    tag += (char)(payload & 0x7F);
    return tag + std::string(payload, '\x00');
}
}  // namespace

TEST(aac_stereo_is_decoded_with_each_channel_its_own_tone) {
    mr::AacDecoder d;
    std::string pcm = decode(readFile("tone_44100_stereo.aac"), 1000, d);
    CHECK(d.formatKnown());
    CHECK_EQ(d.sampleRate(), 44100);
    CHECK_EQ(d.channels(), 2);
    CHECK(pcm.size() >= 20 * 1024 * 4);            // 0.6 s are about 26 frames
    CHECK_EQ(pcm.size() % (1024 * 4), (size_t)0);  // whole frames of 1024 samples
    CHECK(strength(pcm, 0, 1000, 44100) > 0.08);   // the sine of ffmpeg has the amplitude 0.125
    CHECK(strength(pcm, 0, 2000, 44100) < 0.01);
    CHECK(strength(pcm, 1, 2000, 44100) > 0.08);
    CHECK(strength(pcm, 1, 1000, 44100) < 0.01);
}

TEST(aac_gives_the_same_audio_whatever_the_size_of_the_pieces) {
    std::string aac = readFile("tone_44100_stereo.aac");
    mr::AacDecoder whole;
    std::string reference = decode(aac, aac.size(), whole);
    CHECK(!reference.empty());
    for (size_t step : {(size_t)1, (size_t)7, (size_t)417, (size_t)4096}) {
        mr::AacDecoder d;
        CHECK(decode(aac, step, d) == reference);
    }
}

TEST(aac_mono_becomes_stereo_with_the_same_signal_in_both_channels) {
    mr::AacDecoder d;
    std::string pcm = decode(readFile("tone_48000_mono.aac"), 500, d);
    CHECK_EQ(d.sampleRate(), 48000);
    CHECK_EQ(d.channels(), 1);  // what the stream has; the output is stereo
    CHECK(pcm.size() > 10 * 1024 * 4);
    const int16_t* s = (const int16_t*)pcm.data();
    bool same = true;
    for (size_t i = 0; i < pcm.size() / 4; i++) same = same && s[2 * i] == s[2 * i + 1];
    CHECK(same);
    CHECK(strength(pcm, 0, 1000, 48000) > 0.08);
}

TEST(aac_five_one_is_mixed_down_to_stereo) {
    mr::AacDecoder d;
    std::string pcm = decode(readFile("tone_48000_51.aac"), 800, d);
    CHECK(d.formatKnown());
    CHECK_EQ(d.sampleRate(), 48000);
    CHECK_EQ(d.channels(), 6);
    CHECK(pcm.size() > 10 * 1024 * 4);
    // the tone is in the front channels; both sides of the mix have it
    CHECK(strength(pcm, 0, 1000, 48000) > 0.02);
    CHECK(strength(pcm, 1, 1000, 48000) > 0.02);
}

TEST(aac_the_rate_comes_from_the_decoder_whatever_the_header_said) {
    mr::AacDecoder d;
    std::string pcm = decode(readFile("tone_22050_stereo.aac"), 1000, d);
    CHECK(d.formatKnown());
    int rate = d.sampleRate();
    CHECK(rate == 22050 || rate == 44100);  // a stream of 24 kHz or less may be decoded upsampled (implicit SBR)
    CHECK(pcm.size() > 10 * 1024 * 4);
    CHECK(strength(pcm, 0, 1000, rate) > 0.08);
    CHECK(strength(pcm, 1, 2000, rate) > 0.08);
}

TEST(aac_skips_an_id3_tag_and_junk_in_front) {
    std::string aac = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(aac, 700, plain);
    {
        mr::AacDecoder d;
        CHECK(decode(id3Tag(300) + aac, 333, d) == reference);
        CHECK(d.skippedBytes() >= 310);
    }
    {
        mr::AacDecoder d;
        std::string junk(777, '\x11');  // a stream may start anywhere
        CHECK(decode(junk + aac, 333, d) == reference);
        CHECK(d.skippedBytes() >= 777);
    }
}

TEST(aac_a_stream_cut_in_the_middle_of_a_frame_starts_at_the_next_one) {
    std::string aac = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(aac, aac.size(), plain);
    mr::AacDecoder d;
    std::string pcm = decode(aac.substr(100), 1000, d);  // the first frame starts before byte 100 and is half there
    CHECK(d.formatKnown());
    CHECK(pcm.size() == reference.size() - 4096 * 1 || pcm.size() == reference.size() - 4096 * 2);  // the frames that were cut
    CHECK(strength(pcm, 0, 1000, 44100) > 0.08);
}

TEST(aac_a_damaged_frame_is_skipped_and_the_rest_plays) {
    std::string aac = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(aac, 4096, plain);
    aac[aac.size() / 2] ^= 0x55;
    aac[aac.size() / 2 + 1] ^= 0xAA;
    mr::AacDecoder d;
    std::string pcm = decode(aac, 4096, d);
    CHECK(pcm.size() > reference.size() / 2);
    CHECK(pcm.size() <= reference.size());
    CHECK(pcm.size() % 4096 == 0);
}

TEST(aac_bytes_that_are_no_stream_give_no_audio_and_do_not_pile_up) {
    mr::AacDecoder d;
    std::string noise(200000, 0);
    uint32_t x = 12345;
    for (char& c : noise) {
        x = x * 1664525u + 1013904223u;
        c = (char)(x >> 24);
    }
    std::string pcm = decode(noise, 1500, d);
    CHECK(pcm.empty() || pcm.size() < 20 * 4096);  // a false header that decodes by chance is rare; a lot of audio would be wrong
    CHECK(d.skippedBytes() > 150000);
    CHECK(d.bufferedBytes() <= 16 * 1024 + 2048);
}

TEST(aac_a_frame_that_claims_to_be_huge_does_not_hold_the_stream) {
    mr::AacDecoder d;
    // a valid header (44.1 kHz stereo LC) with the frame length 8191: more than the buffer ever holds when a real frame follows
    std::string head;
    head += '\xFF';
    head += '\xF1';
    head += '\x50';
    head += '\x83';
    head += '\xFF';
    head += '\xFF';
    head += '\xFC';
    std::string real = readFile("tone_44100_stereo.aac");
    std::string pcm = decode(head + std::string(100, 'x') + real + real, 500, d);
    CHECK(d.bufferedBytes() <= 16 * 1024 + 2048);
    CHECK(pcm.size() > 15 * 4096);  // the false frame is found out when its 8191 bytes are there and the next header is not; the real ones follow
}

TEST(aac_a_header_with_a_rate_that_does_not_exist_is_no_header) {
    std::string real = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(real, real.size(), plain);
    size_t first = ((size_t)((uint8_t)real[3] & 3) << 11) | ((size_t)(uint8_t)real[4] << 3) | ((uint8_t)real[5] >> 5);
    // a header with the rate index 15 that claims a frame of its own 7 bytes and the first real frame: the sync word after it is the second real frame. It is no frame,
    // so the first real frame must not be lost with it.
    size_t claim = 7 + first;
    std::string fake;
    fake += '\xFF';
    fake += '\xF1';
    fake += (char)(0x40 | (15 << 2));
    fake += (char)(0x80 | ((claim >> 11) & 3));
    fake += (char)((claim >> 3) & 0xFF);
    fake += (char)(((claim & 7) << 5) | 0x1F);
    fake += '\xFC';
    mr::AacDecoder d;
    CHECK(decode(fake + real, 1000, d) == reference);
}

TEST(aac_a_tag_that_looks_like_the_start_of_one_inside_the_stream_is_no_tag) {
    std::string real = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(real, real.size(), plain);
    std::string fake = std::string("ID3\x04\x00\x00\x7F\x7F\x7F\x7F", 10);  // would be a tag of 256 MB
    mr::AacDecoder d;
    std::string pcm = decode(real + fake + real, 1000, d);
    CHECK(pcm.size() >= 2 * reference.size() - 4096);
}

TEST(aac_a_frame_of_another_rate_in_the_stream_is_not_played) {
    std::string stereo = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(stereo, stereo.size(), plain);
    mr::AacDecoder d;
    std::string pcm = decode(stereo + readFile("tone_48000_mono.aac"), 1000, d);
    CHECK_EQ(d.sampleRate(), 44100);
    CHECK(pcm.size() >= reference.size());
    CHECK(pcm.size() <= reference.size() + 4096);  // the last frame of the first stream, that waited for the header of a next one
}

TEST(aac_more_than_six_channels_cannot_be_played_and_the_input_says_so) {
    mr::AacDecoder d;
    std::string pcm = decode(readFile("tone_48000_71.aac"), 1000, d);
    CHECK(pcm.empty());
    CHECK(d.unsupported());
    CHECK(!d.formatKnown());
    Result r = run(readFile("tone_48000_71.aac"), 1000, "audio/aac");
    CHECK(!r.error.empty());
    CHECK(r.pcm.empty());
}

TEST(input_plays_aac_by_the_content_type) {
    std::string aac = readFile("tone_44100_stereo.aac");
    mr::AacDecoder plain;
    std::string reference = decode(aac, aac.size(), plain);
    for (const char* type : {"audio/aac", "audio/aacp", "audio/x-aac", "audio/AAC"}) {
        Result r = run(aac, 900, type);
        CHECK(r.error.empty());
        CHECK(r.known);
        CHECK_EQ(r.rate, 44100);
        CHECK(r.pcm == reference);
    }
}

TEST(input_plays_aac_recognised_by_its_first_bytes_when_the_type_says_nothing) {
    std::string aac = readFile("tone_44100_stereo.aac");
    Result a = run(aac, 777, "application/octet-stream");
    CHECK(a.error.empty());
    CHECK_EQ(a.rate, 44100);
    CHECK(strength(a.pcm, 1, 2000, 44100) > 0.08);
    Result b = run(aac, 777, "");
    CHECK(b.error.empty());
    CHECK(b.pcm == a.pcm);
    Result c = run(id3Tag(40) + aac, 777, "");
    CHECK(c.error.empty());
    // an ID3 tag in front does not tell what follows; the first frame is looked for in the stream
    CHECK(c.pcm == a.pcm);
}

TEST(input_does_not_take_mp3_for_aac_nor_aac_for_mp3) {
    Result mp3 = run(readFile("tone_44100_stereo.mp3"), 777, "");
    CHECK(mp3.error.empty());
    CHECK(strength(mp3.pcm, 0, 1000, 44100) > 0.08);
    Result mp3id3 = run(readFile("tone_44100_stereo_id3.mp3"), 777, "application/octet-stream");
    CHECK(mp3id3.error.empty());
    CHECK(strength(mp3id3.pcm, 0, 1000, 44100) > 0.08);
}

TEST(input_converts_the_rate_of_an_aac_stream_to_the_rate_of_the_group) {
    Result r = run(readFile("tone_22050_stereo.aac"), 1000, "audio/aac");
    CHECK(r.error.empty());
    CHECK(r.rate == 44100 || r.rate == 48000);
    CHECK(r.pcm.size() > 10 * 1024 * 4);
    CHECK(strength(r.pcm, 0, 1000, r.rate) > 0.05);
}

TEST(input_reads_aac_with_icy_titles_and_chunks) {
    std::string aac = readFile("tone_44100_stereo.aac");
    std::string body;
    size_t metaint = 2000;
    int n = 0;
    for (size_t i = 0; i < aac.size(); i += metaint) {
        body += aac.substr(i, std::min(metaint, aac.size() - i));
        if (aac.size() - i >= metaint) {
            if (n++ == 0) {
                std::string t = "StreamTitle='Artist - Song';";
                t.resize(32, '\0');
                body += std::string(1, (char)2) + t;
            } else {
                body += std::string(1, '\0');
            }
        }
    }
    mr::InputPipeline p;
    std::string pcm;
    p.setSink([&](const uint8_t* d, size_t n2) { pcm.append((const char*)d, n2); });
    std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: audio/aacp\r\nicy-metaint: 2000\r\n\r\n" + body;
    for (size_t i = 0; i < wire.size(); i += 321) p.feed((const uint8_t*)wire.data() + i, std::min((size_t)321, wire.size() - i));
    CHECK(p.ok());
    CHECK_EQ(p.title(), std::string("Artist - Song"));
    mr::AacDecoder plain;
    CHECK(pcm == decode(aac, aac.size(), plain));
}

TEST(input_runs_only_the_aac_decoder_through_the_heavy_hook_and_gives_the_same_audio) {
    std::string aac = readFile("tone_44100_stereo.aac");
    Result reference = run(aac, 900, "audio/aac");
    int calls = 0;
    mr::InputPipeline p;
    std::string pcm;
    p.setSink([&](const uint8_t* d, size_t n) { pcm.append((const char*)d, n); });
    p.setHeavy([&](const std::function<void()>& f) {
        calls++;
        f();
        return true;
    });
    std::string all = "HTTP/1.1 200 OK\r\nContent-Type: audio/aac\r\n\r\n" + aac;
    for (size_t i = 0; i < all.size(); i += 900) p.feed((const uint8_t*)all.data() + i, std::min((size_t)900, all.size() - i));
    p.finish();
    CHECK(p.ok());
    CHECK(calls >= 7);  // once per piece of the stream that reaches the decoder (7.5 KB in pieces of 900 bytes)
    CHECK(pcm == reference.pcm);

    // an MP3 stream does not need it
    int mp3Calls = 0;
    mr::InputPipeline q;
    q.setSink([&](const uint8_t*, size_t) {});
    q.setHeavy([&](const std::function<void()>& f) {
        mp3Calls++;
        f();
        return true;
    });
    std::string mp3 = "HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\n\r\n" + readFile("tone_44100_stereo.mp3");
    q.feed((const uint8_t*)mp3.data(), mp3.size());
    CHECK(q.ok());
    CHECK_EQ(mp3Calls, 0);
}

TEST(input_fails_with_a_message_when_the_heavy_hook_cannot_run_the_decoder) {
    std::string aac = readFile("tone_44100_stereo.aac");
    mr::InputPipeline p;
    size_t out = 0;
    p.setSink([&](const uint8_t*, size_t n) { out += n; });
    p.setHeavy([&](const std::function<void()>&) { return false; });  // no memory for the big stack
    std::string all = "HTTP/1.1 200 OK\r\nContent-Type: audio/aac\r\n\r\n" + aac;
    p.feed((const uint8_t*)all.data(), all.size());
    CHECK(!p.ok());
    CHECK(p.error().find("memory") != std::string::npos);
    CHECK_EQ(out, (size_t)0);
}

TEST(input_names_the_kind_of_the_stream_it_plays) {
    struct Case {
        const char* file;
        const char* type;
        const char* kind;
    } cases[] = {{"tone_44100_stereo.aac", "audio/aac", "aac"},
                 {"tone_44100_stereo.mp3", "audio/mpeg", "mp3"},
                 {"tone_44100_stereo.flac", "audio/flac", "flac"},
                 {"tone_44100_stereo.mp3", "", "mp3"}};
    for (const Case& c : cases) {
        mr::InputPipeline p;
        p.setSink([](const uint8_t*, size_t) {});
        std::string all = std::string("HTTP/1.1 200 OK\r\n") + (c.type[0] ? std::string("Content-Type: ") + c.type + "\r\n" : "") + "\r\n" + readFile(c.file);
        p.feed((const uint8_t*)all.data(), all.size());
        CHECK_EQ(std::string(p.kindName()), std::string(c.kind));
    }
    mr::InputPipeline none;
    CHECK_EQ(std::string(none.kindName()), std::string("?"));
}
