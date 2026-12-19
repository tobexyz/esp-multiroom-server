// FLAC from a byte stream (a file or radio over HTTP): the metadata blocks are read (STREAMINFO sets the format, the rest is skipped), the frames are found without an index
// (a frame ends where the next one starts and decodes with both CRCs right; a damaged frame is dropped when the next one decodes) and decoded with the decoder of esp-sendspin-core.
// Mono is made stereo; 8 to 24 bit streams come out as 16 bit (the rate is the caller's business: the input pipeline converts it).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "flac.h"

namespace mr {

class FlacInput {
public:
    typedef std::function<void(const uint8_t*, size_t)> Sink;

    void feed(const uint8_t* data, size_t len, const Sink& sink);
    /// The stream ended: the frame that is waiting for a successor is decoded.
    void finish(const Sink& sink);

    bool formatKnown() const { return known_; }
    int sampleRate() const { return decoder_.info().sampleRate; }
    int channels() const { return decoder_.info().channels; }
    bool failed() const { return !error_.empty(); }
    const std::string& error() const { return error_; }

private:
    enum State { Marker, TagSkip, Blocks, Skipping, Frames };
    bool parseHeader();
    bool skipping();
    void frames(const Sink& sink, bool atEnd);
    bool tryFrame(size_t from, size_t to, const Sink& sink);
    static bool syncAt(const std::vector<uint8_t>& b, size_t i) { return i + 1 < b.size() && b[i] == 0xFF && (b[i + 1] & 0xFE) == 0xF8; }

    State state_ = Marker;
    std::vector<uint8_t> buf_;
    std::vector<uint8_t> header_;  // "fLaC" and the STREAMINFO block
    sp::FlacDecoder decoder_;
    size_t skip_ = 0;       // bytes of a long metadata block still to skip
    bool skipLast_ = false;
    bool known_ = false;
    std::string error_;
    std::vector<int16_t> samples_;
    std::vector<int16_t> stereo_;
};

}  // namespace mr
