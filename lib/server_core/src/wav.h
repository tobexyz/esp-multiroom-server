// The header of a WAV stream: the format of the PCM that follows and where it starts. Plain PCM and the extensible form with a PCM sub format; other chunks
// (LIST ...) are skipped. A stream that has no end names a data size of 0 or 0xFFFFFFFF.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace mr {

struct WavInfo {
    int sampleRate = 0;
    int channels = 0;
    int bitDepth = 0;
    uint32_t dataBytes = 0;
    bool streaming() const { return dataBytes == 0 || dataBytes == 0xFFFFFFFFu; }
};

class WavHeaderParser {
public:
    /// @return the bytes of {@code data} that belong to the header; when {@link #done()} the rest is audio
    size_t feed(const uint8_t* data, size_t len);
    bool done() const { return done_; }
    bool failed() const { return failed_; }
    const WavInfo& info() const { return info_; }

private:
    bool step();
    std::string buf_;
    size_t pos_ = 0;       // the next chunk header in buf_
    bool sawRiff_ = false;
    bool sawFmt_ = false;
    bool done_ = false;
    bool failed_ = false;
    WavInfo info_;
};

}  // namespace mr
