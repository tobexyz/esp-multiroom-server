#include "check.h"
#include "input.h"

namespace {

void le16(std::string& s, uint16_t v) { s += (char)(v & 255); s += (char)(v >> 8); }
void le32(std::string& s, uint32_t v) { le16(s, v & 0xFFFF); le16(s, v >> 16); }

std::string wavHeader(int rate, int channels, int bits, uint32_t dataBytes) {
    std::string s = "RIFF";
    le32(s, 36 + dataBytes);
    s += "WAVEfmt ";
    le32(s, 16);
    le16(s, 1);
    le16(s, channels);
    le32(s, rate);
    le32(s, rate * channels * bits / 8);
    le16(s, channels * bits / 8);
    le16(s, bits);
    s += "data";
    le32(s, dataBytes);
    return s;
}

std::string pcm(size_t bytes) {
    std::string s(bytes, 0);
    for (size_t i = 0; i < bytes; i++) s[i] = (char)(i * 31 + 7);
    return s;
}

std::string icyBlock(const std::string& text) {
    std::string b = text;
    size_t units = (b.size() + 15) / 16;
    b.resize(units * 16, '\0');
    return std::string(1, (char)units) + b;
}

std::string chunked(const std::string& body, size_t piece) {
    std::string out;
    for (size_t i = 0; i < body.size(); i += piece) {
        size_t n = std::min(piece, body.size() - i);
        char head[16];
        snprintf(head, sizeof(head), "%zx\r\n", n);
        out += head + body.substr(i, n) + "\r\n";
    }
    return out + "0\r\n\r\n";
}

struct Run {
    std::string audio;
    mr::InputPipeline pipeline;
    explicit Run(const mr::InputPipeline::Config& cfg = mr::InputPipeline::Config()) : pipeline(cfg) {
        pipeline.setSink([this](const uint8_t* p, size_t n) { audio.append((const char*)p, n); });
    }
    void feed(const std::string& wire, size_t step) {
        for (size_t i = 0; i < wire.size(); i += step) pipeline.feed((const uint8_t*)wire.data() + i, std::min(step, wire.size() - i));
    }
};
}  // namespace

TEST(input_plays_a_wav_stream_whatever_the_size_of_the_pieces) {
    std::string audio = pcm(8000);
    std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 2, 16, 0xFFFFFFFFu) + audio;
    for (size_t step : {(size_t)1, (size_t)7, (size_t)100, wire.size()}) {
        Run r;
        r.feed(wire, step);
        CHECK(r.pipeline.ok());
        CHECK(r.pipeline.formatKnown());
        CHECK_EQ(r.pipeline.format().sampleRate, 44100);
        CHECK_EQ(r.pipeline.format().channels, 2);
        CHECK_EQ(r.audio, audio);
    }
}

TEST(input_reads_chunked_wav_with_icy_titles) {
    std::string audio = pcm(5000);
    std::string body;  // the stream with a block of metadata after every 1000 bytes
    std::string raw = wavHeader(48000, 2, 16, 0) + audio;
    size_t metaint = 1000;
    int n = 0;
    for (size_t i = 0; i < raw.size(); i += metaint) {
        body += raw.substr(i, std::min(metaint, raw.size() - i));
        if (raw.size() - i >= metaint) body += n++ == 0 ? icyBlock("StreamTitle='Artist - Song';") : std::string(1, '\0');
    }
    std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: audio/x-wav\r\nicy-metaint: 1000\r\nTransfer-Encoding: chunked\r\n\r\n" + chunked(body, 333);
    for (size_t step : {(size_t)1, (size_t)50, wire.size()}) {
        Run r;
        r.feed(wire, step);
        CHECK(r.pipeline.ok());
        CHECK_EQ(r.audio, audio);
        CHECK_EQ(r.pipeline.title(), std::string("Artist - Song"));
        CHECK(r.pipeline.takeTitleChanged());
        CHECK(!r.pipeline.takeTitleChanged());
    }
}

TEST(input_plays_raw_pcm_from_the_content_type_or_the_settings) {
    std::string audio = pcm(4000);
    {
        Run r;
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/L16;rate=48000;channels=2\r\n\r\n" + audio, 64);
        CHECK(r.pipeline.ok());
        CHECK_EQ(r.pipeline.format().sampleRate, 48000);
        std::string swapped = audio;  // audio/L16 is in network byte order: the players get little endian
        for (size_t i = 0; i + 1 < swapped.size(); i += 2) std::swap(swapped[i], swapped[i + 1]);
        CHECK_EQ(r.audio, swapped);
    }
    {
        mr::InputPipeline::Config cfg;
        cfg.format = "pcm";
        cfg.rate = 44100;
        Run r(cfg);
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n\r\n" + audio, 64);
        CHECK(r.pipeline.ok());
        CHECK_EQ(r.pipeline.format().sampleRate, 44100);
        CHECK_EQ(r.audio, audio);
    }
}

TEST(input_recognises_wav_by_its_start_when_the_type_says_nothing) {
    std::string audio = pcm(400);
    Run r;
    r.feed("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n\r\n" + wavHeader(44100, 2, 16, 400) + audio, 17);
    CHECK(r.pipeline.ok());
    CHECK_EQ(r.audio, audio);
}

TEST(input_tells_a_redirect) {
    Run r;
    r.feed("HTTP/1.1 302 Found\r\nLocation: http://other.example:8000/live\r\n\r\n", 5);
    CHECK(r.pipeline.redirect());
    CHECK_EQ(r.pipeline.location(), std::string("http://other.example:8000/live"));
    CHECK(r.audio.empty());
}

TEST(input_says_why_it_can_not_play) {
    {
        Run r;
        r.feed("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", 100);
        CHECK(!r.pipeline.ok());
        CHECK(r.pipeline.error().find("404") != std::string::npos);
    }
    {
        Run r;
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/ogg\r\n\r\nxxxx", 100);
        CHECK(!r.pipeline.ok());
        CHECK(r.pipeline.error().find("not supported") != std::string::npos);
    }
    {
        Run r;  // more than two channels
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 6, 16, 120) + pcm(120), 100);
        CHECK(!r.pipeline.ok());
        CHECK(r.pipeline.error().find("6 channels") != std::string::npos);
    }
    {
        Run r;  // a rate that cannot be converted
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44101, 2, 16, 100) + pcm(100), 100);
        CHECK(!r.pipeline.ok());
        CHECK(r.pipeline.error().find("44101") != std::string::npos);
    }
    {
        Run r;
        r.feed("not http", 100);
        CHECK(!r.pipeline.ok());
    }
}

// ---- other rates, depths and channel counts are converted to 16 bit stereo at 44.1 or 48 kHz

namespace {
std::string i16(const std::vector<int>& v) {
    std::string s;
    for (int x : v) {
        s += (char)(x & 0xFF);
        s += (char)((x >> 8) & 0xFF);
    }
    return s;
}
std::vector<int16_t> samples(const std::string& pcm) {
    std::vector<int16_t> v(pcm.size() / 2);
    memcpy(v.data(), pcm.data(), v.size() * 2);
    return v;
}
}  // namespace

TEST(input_a_wav_of_another_rate_is_converted_to_the_rate_of_its_family) {
    std::string audio = pcm(22050 * 4);  // one second at 22.05 kHz
    Run r;
    r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(22050, 2, 16, (uint32_t)audio.size()) + audio, 700);
    r.pipeline.finish();
    CHECK(r.pipeline.ok());
    CHECK_EQ(r.pipeline.format().sampleRate, 44100);
    CHECK_EQ(r.pipeline.format().channels, 2);
    CHECK_EQ(r.pipeline.format().bitDepth, 16);
    CHECK(std::abs((long)(r.audio.size() / 4) - 44100) <= 2);
    Run r2;
    std::string audio96 = pcm(96000 * 4);
    r2.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(96000, 2, 16, (uint32_t)audio96.size()) + audio96, 1000);
    r2.pipeline.finish();
    CHECK_EQ(r2.pipeline.format().sampleRate, 48000);
    CHECK(std::abs((long)(r2.audio.size() / 4) - 48000) <= 2);
}

TEST(input_mono_and_other_depths_become_16_bit_stereo) {
    {
        Run r;  // mono 16 bit: both channels get it
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 1, 16, 8) + i16({100, -200, 300, -400}), 100);
        CHECK(r.pipeline.ok());
        std::vector<int16_t> v = samples(r.audio);
        CHECK(v == (std::vector<int16_t>{100, 100, -200, -200, 300, 300, -400, -400}));
    }
    {
        Run r;  // 24 bit stereo: the top 16 bits, rounded, clamped
        std::string data;
        for (int v : {0x123456, -0x123456, 0x7FFFFF, -0x800000}) {
            data += (char)(v & 0xFF);
            data += (char)((v >> 8) & 0xFF);
            data += (char)((v >> 16) & 0xFF);
        }
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(48000, 2, 24, 12) + data, 5);
        CHECK(r.pipeline.ok());
        CHECK(samples(r.audio) == (std::vector<int16_t>{0x1234, -0x1234, 32767, -32768}));
    }
    {
        Run r;  // 8 bit is unsigned in WAV
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 2, 8, 4) + std::string("\x80\xFF\x00\x90", 4), 100);
        CHECK(r.pipeline.ok());
        CHECK(samples(r.audio) == (std::vector<int16_t>{0, 127 * 256, -128 * 256, 16 * 256}));
    }
    {
        Run r;  // 32 bit integer: the top 16 bits
        std::string data;
        for (int32_t v : {0x12345678, -0x12345678}) {
            for (int i = 0; i < 4; i++) data += (char)((v >> (8 * i)) & 0xFF);
        }
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 2, 32, 8) + data, 3);
        CHECK(r.pipeline.ok());
        CHECK(samples(r.audio) == (std::vector<int16_t>{0x1234, -0x1234}));
    }
}

TEST(input_audio_l16_is_big_endian_as_the_standard_says) {
    Run r;
    // 0x1234 and -2 in network byte order
    r.feed(std::string("HTTP/1.1 200 OK\r\nContent-Type: audio/L16;rate=44100;channels=2\r\n\r\n") + std::string("\x12\x34\xFF\xFE", 4), 3);
    CHECK(r.pipeline.ok());
    CHECK(samples(r.audio) == (std::vector<int16_t>{0x1234, -2}));
    // the pcm of the settings is little endian
    mr::InputPipeline::Config cfg;
    cfg.format = "pcm";
    cfg.rate = 48000;
    Run little(cfg);
    little.feed(std::string("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n\r\n") + std::string("\x34\x12\xFE\xFF", 4), 3);
    CHECK(samples(little.audio) == (std::vector<int16_t>{0x1234, -2}));
}

TEST(input_a_frame_that_is_cut_by_the_pieces_is_not_lost) {
    std::string audio = i16({1, 2, 3, 4, 5, 6});
    for (size_t step : {(size_t)1, (size_t)3, (size_t)5}) {
        Run r;
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 2, 16, 12) + audio, step);
        CHECK(samples(r.audio) == (std::vector<int16_t>{1, 2, 3, 4, 5, 6}));
    }
    Run mono24;  // three bytes per frame, fed one by one
    std::string data;
    for (int v : {0x010203, -0x010203}) {
        data += (char)(v & 0xFF);
        data += (char)((v >> 8) & 0xFF);
        data += (char)((v >> 16) & 0xFF);
    }
    mono24.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 1, 24, 6) + data, 1);
    CHECK(samples(mono24.audio) == (std::vector<int16_t>{0x0102, 0x0102, -0x0102, -0x0102}));
}
