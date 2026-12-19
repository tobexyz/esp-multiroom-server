#include "check.h"
#include "wav.h"

namespace {
void le16(std::string& s, uint16_t v) { s += (char)(v & 255); s += (char)(v >> 8); }
void le32(std::string& s, uint32_t v) { le16(s, v & 0xFFFF); le16(s, v >> 16); }

std::string wavHeader(int rate, int channels, int bits, uint32_t dataBytes, bool withList = false, bool extensible = false) {
    std::string s = "RIFF";
    le32(s, 36 + dataBytes);
    s += "WAVE";
    s += "fmt ";
    le32(s, extensible ? 40 : 16);
    le16(s, extensible ? 0xFFFE : 1);
    le16(s, channels);
    le32(s, rate);
    le32(s, rate * channels * bits / 8);
    le16(s, channels * bits / 8);
    le16(s, bits);
    if (extensible) {
        le16(s, 22);
        le16(s, bits);
        le32(s, 3);
        le16(s, 1);  // the PCM sub format
        s += std::string("\x00\x00\x00\x00\x10\x00\x80\x00\x00\xAA\x00\x38\x9B\x71", 14);
    }
    if (withList) {
        s += "LIST";
        le32(s, 5);
        s += "INFOx";
        s += '\0';  // padded to even
    }
    s += "data";
    le32(s, dataBytes);
    return s;
}
}  // namespace

TEST(wav_header_gives_the_format_and_where_the_audio_starts) {
    std::string h = wavHeader(44100, 2, 16, 1000) + "AUDIO";
    for (size_t step : {(size_t)1, (size_t)5, h.size()}) {
        mr::WavHeaderParser p;
        size_t used = 0;
        for (size_t i = 0; i < h.size() && !p.done() && !p.failed(); i += step) used += p.feed((const uint8_t*)h.data() + i, std::min(step, h.size() - i));
        CHECK(p.done());
        CHECK(!p.failed());
        CHECK_EQ(p.info().sampleRate, 44100);
        CHECK_EQ(p.info().channels, 2);
        CHECK_EQ(p.info().bitDepth, 16);
        CHECK_EQ(p.info().dataBytes, (uint32_t)1000);
        CHECK_EQ(used, wavHeader(44100, 2, 16, 1000).size());
    }
}

TEST(wav_header_skips_other_chunks_and_knows_extensible_pcm) {
    mr::WavHeaderParser p;
    std::string h = wavHeader(48000, 2, 16, 0xFFFFFFFFu, true, true);
    p.feed((const uint8_t*)h.data(), h.size());
    CHECK(p.done() && !p.failed());
    CHECK_EQ(p.info().sampleRate, 48000);
    CHECK(p.info().streaming());  // the size of a stream that has no end is 0 or 0xFFFFFFFF
}

TEST(wav_header_refuses_what_is_not_pcm) {
    mr::WavHeaderParser p;
    std::string h = wavHeader(48000, 2, 16, 100);
    h[20] = 3;  // the format tag: float
    p.feed((const uint8_t*)h.data(), h.size());
    CHECK(p.failed());
    mr::WavHeaderParser q;
    std::string junk = "OggS....not a wav file at all, long enough to be a header";
    q.feed((const uint8_t*)junk.data(), junk.size());
    CHECK(q.failed());
}
