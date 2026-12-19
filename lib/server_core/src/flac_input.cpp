#include "flac_input.h"

#include <cstring>

namespace mr {

namespace {
const size_t kMaxBuffer = 256 * 1024;  // no frame of 16 bit stereo with a block of 8192 samples is nearly that long
}

void FlacInput::feed(const uint8_t* data, size_t len, const Sink& sink) {
    if (failed()) return;
    buf_.insert(buf_.end(), data, data + len);
    if (state_ != Frames && !parseHeader()) return;
    if (state_ == Frames) frames(sink, false);
}

void FlacInput::finish(const Sink& sink) {
    if (!failed() && state_ == Frames) frames(sink, true);
}

/// Reads the marker and the metadata blocks as far as the bytes go. @return true once the frames begin
bool FlacInput::parseHeader() {
    if (state_ == Skipping || state_ == TagSkip) return skipping();
    if (state_ == Marker) {
        // an ID3v2 tag may come first: skipped as a whole
        if (buf_.size() >= 3 && memcmp(buf_.data(), "ID3", 3) == 0) {
            if (buf_.size() < 10) return false;
            size_t size = ((size_t)(buf_[6] & 0x7F) << 21) | ((size_t)(buf_[7] & 0x7F) << 14) | ((size_t)(buf_[8] & 0x7F) << 7) | (buf_[9] & 0x7F);
            skip_ = 10 + size;
            skipLast_ = false;
            state_ = TagSkip;
            return skipping();
        }
        if (buf_.size() < 4) return false;
        if (memcmp(buf_.data(), "fLaC", 4) != 0) {
            error_ = "the stream is not FLAC (no fLaC marker)";
            return false;
        }
        buf_.erase(buf_.begin(), buf_.begin() + 4);
        header_ = {'f', 'L', 'a', 'C'};
        state_ = Blocks;
    }
    bool first = header_.size() == 4;
    for (;;) {
        if (buf_.size() < 4) return false;
        bool last = (buf_[0] & 0x80) != 0;
        int type = buf_[0] & 0x7F;
        size_t length = ((size_t)buf_[1] << 16) | ((size_t)buf_[2] << 8) | buf_[3];
        if (first && (type != 0 || length != 34)) {
            error_ = "the FLAC stream does not start with STREAMINFO";
            return false;
        }
        if (type == 0) {
            if (buf_.size() < 4 + length) return false;
            if (first) {
                header_.push_back(0x80);  // the one block of the codec header is the last
                header_.insert(header_.end(), buf_.begin() + 1, buf_.begin() + 4 + (long)length);
                if (!decoder_.init(header_.data(), header_.size())) {
                    error_ = decoder_.error();
                    return false;
                }
                const sp::FlacDecoder::Info& i = decoder_.info();
                if (i.bitsPerSample != 16 || (i.sampleRate != 44100 && i.sampleRate != 48000)) {
                    error_ = "only 16 bit FLAC at 44100 or 48000 Hz can be played, not " + std::to_string(i.sampleRate) + " Hz, " + std::to_string(i.channels) +
                             " channels, " + std::to_string(i.bitsPerSample) + " bit";
                    return false;
                }
                known_ = true;
                first = false;
            }
        } else if (first) {
            error_ = "the FLAC stream does not start with STREAMINFO";
            return false;
        }
        // any other block (comments, pictures, padding) is skipped, however long it is
        if (buf_.size() < 4 + length) {
            // a long block (a picture): drop what is there and count down the rest
            skip_ = 4 + length - buf_.size();
            buf_.clear();
            skipLast_ = last;
            state_ = Skipping;
            return skipping();
        }
        buf_.erase(buf_.begin(), buf_.begin() + 4 + (long)length);
        if (last) {
            state_ = Frames;
            return true;
        }
    }
}

bool FlacInput::skipping() {
    size_t n = skip_ < buf_.size() ? skip_ : buf_.size();
    buf_.erase(buf_.begin(), buf_.begin() + (long)n);
    skip_ -= n;
    if (skip_ > 0) return false;
    if (state_ == TagSkip) {
        state_ = Marker;
        return parseHeader();
    }
    if (skipLast_) {
        state_ = Frames;
        return true;
    }
    state_ = Blocks;
    return parseHeader();
}

bool FlacInput::tryFrame(size_t from, size_t to, const Sink& sink) {
    samples_.clear();
    int frames = decoder_.decode(buf_.data() + from, to - from, samples_);
    if (frames <= 0) return false;
    int channels = decoder_.info().channels;
    if (channels == 1) {
        stereo_.resize((size_t)frames * 2);
        for (int i = 0; i < frames; i++) stereo_[(size_t)i * 2] = stereo_[(size_t)i * 2 + 1] = samples_[(size_t)i];
        sink((const uint8_t*)stereo_.data(), stereo_.size() * 2);
    } else {
        sink((const uint8_t*)samples_.data(), samples_.size() * 2);
    }
    return true;
}

void FlacInput::frames(const Sink& sink, bool atEnd) {
    for (;;) {
        // the stream must be at the start of a frame; whatever is in front of the first sync code is dropped
        size_t start = 0;
        while (start < buf_.size() && !syncAt(buf_, start)) {
            if (start + 1 == buf_.size() && buf_[start] == 0xFF) break;  // maybe the first half of a sync code
            start++;
        }
        if (start > 0) buf_.erase(buf_.begin(), buf_.begin() + (long)start);
        if (buf_.empty()) return;
        // the candidates for the end of the frame: the next sync codes
        bool progressed = false;
        std::vector<size_t> cands;
        for (size_t i = 2; i + 1 < buf_.size(); i++) {
            if (syncAt(buf_, i)) cands.push_back(i);
        }
        for (size_t k = 0; k < cands.size() && !progressed; k++) {
            if (tryFrame(0, cands[k], sink)) {
                buf_.erase(buf_.begin(), buf_.begin() + (long)cands[k]);
                progressed = true;
            } else if (k + 1 < cands.size() && tryFrame(cands[k], cands[k + 1], sink)) {
                // the first frame is damaged and the next one is whole (it was just emitted): the damaged one is dropped
                buf_.erase(buf_.begin(), buf_.begin() + (long)cands[k + 1]);
                progressed = true;
            }
        }
        if (progressed) continue;
        if (atEnd) {
            // the end of the stream: the rest is the last frame, or nothing that decodes
            if (!buf_.empty()) tryFrame(0, buf_.size(), sink);
            buf_.clear();
            return;
        }
        if (buf_.size() > kMaxBuffer) {  // nothing in this much data decodes: start looking again after the first byte
            buf_.erase(buf_.begin());
            continue;
        }
        return;
    }
}

}  // namespace mr
