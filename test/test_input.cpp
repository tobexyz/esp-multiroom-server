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
        CHECK_EQ(r.audio, audio);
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
        Run r;  // a wav that is not 16 bit stereo at 44.1 or 48 kHz
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(22050, 2, 16, 100) + pcm(100), 100);
        CHECK(!r.pipeline.ok());
        CHECK(r.pipeline.error().find("22050") != std::string::npos);
    }
    {
        Run r;
        r.feed("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n\r\n" + wavHeader(44100, 1, 16, 100) + pcm(100), 100);
        CHECK(!r.pipeline.ok());
    }
    {
        Run r;
        r.feed("not http", 100);
        CHECK(!r.pipeline.ok());
    }
}
