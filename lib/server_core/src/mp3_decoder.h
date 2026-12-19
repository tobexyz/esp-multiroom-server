// An MP3 decoder for the input: bytes of an MP3 stream in, PCM (16 bit stereo, interleaved, little endian) out. Frames are found in the stream (junk and an ID3v2 tag in
// front are skipped, a stream may start anywhere), a mono stream is made stereo. It uses minimp3 (public domain, see THIRD_PARTY_NOTICES.md). Plain C++.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace mr {

class Mp3Decoder {
public:
    typedef std::function<void(const uint8_t*, size_t)> Sink;

    Mp3Decoder();
    ~Mp3Decoder();

    /// @param pcm is called with the audio of every frame that was decoded
    void feed(const uint8_t* data, size_t len, const Sink& pcm);

    /// True after the first frame was decoded.
    bool formatKnown() const { return rate_ > 0; }
    int sampleRate() const { return rate_; }
    /// The channels of the stream (1 or 2); the output is always stereo.
    int channels() const { return channels_; }
    uint32_t frames() const { return frames_; }
    /// Bytes thrown away because they were no frame (junk, tags).
    uint64_t skippedBytes() const { return skipped_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::vector<uint8_t> buf_;
    size_t id3Left_ = 0;  // bytes of an ID3v2 tag still to skip
    int rate_ = 0;
    int channels_ = 0;
    uint32_t frames_ = 0;
    uint64_t skipped_ = 0;
};

}  // namespace mr
