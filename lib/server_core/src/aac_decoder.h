// An AAC decoder for the input: bytes of an ADTS stream (what internet radio sends as audio/aac and audio/aacp) in, PCM (16 bit stereo, interleaved, little endian)
// out. The frames are cut out of the stream here (junk and an ID3v2 tag in front are skipped, a stream may start anywhere, a damaged frame is skipped and the stream
// is looked for again), the decoding is FAAD2 (GPL-2.0-or-later, see THIRD_PARTY_NOTICES.md): AAC LC, HE-AAC (SBR) and HE-AAC v2 (PS), the output at the rate FAAD2
// gives (SBR doubles it). Mono becomes stereo, 5.1 is mixed down. LATM/LOAS and raw AAC (MP4) are not supported. Plain C++ (the C library is behind the cpp).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace mr {

class AacDecoder {
public:
    typedef std::function<void(const uint8_t*, size_t)> Sink;

    AacDecoder();
    ~AacDecoder();

    /// @param pcm is called with the audio of every frame that was decoded
    void feed(const uint8_t* data, size_t len, const Sink& pcm);

    /// The sync word of an ADTS frame at p (2 bytes): 12 bits of 1 and the layer 0. An MPEG audio frame has the layer 1 to 3 there, so this is no MP3.
    static bool isSync(const uint8_t* p) { return p[0] == 0xFF && (p[1] & 0xF6) == 0xF0; }

    /// True after the first frame was decoded.
    bool formatKnown() const { return rate_ > 0; }
    /// The rate of the decoded audio (twice the rate of the header with SBR).
    int sampleRate() const { return rate_; }
    /// The channels of the stream (1, 2 or 6); the output is always stereo.
    int channels() const { return channels_; }
    uint32_t frames() const { return frames_; }
    /// Bytes thrown away because they were no frame (junk, tags, damaged frames).
    uint64_t skippedBytes() const { return skipped_; }
    /// Bytes that wait for the rest of a frame.
    size_t bufferedBytes() const { return buf_.size(); }
    /// True when the stream has a layout that cannot be played (more than 6 channels); nothing is decoded then.
    bool unsupported() const { return unsupported_; }

private:
    struct Impl;
    bool open(const uint8_t* frame, size_t len);
    std::unique_ptr<Impl> impl_;
    std::vector<uint8_t> buf_;
    size_t id3Left_ = 0;  // bytes of an ID3v2 tag still to skip
    int rate_ = 0;
    int channels_ = 0;
    uint32_t frames_ = 0;
    uint64_t skipped_ = 0;
    bool unsupported_ = false;
};

}  // namespace mr
