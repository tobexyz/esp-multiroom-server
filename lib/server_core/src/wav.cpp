#include "wav.h"

namespace mr {

namespace {
const size_t kMaxHeader = 4096;
uint32_t le32(const std::string& s, size_t at) {
    return (uint32_t)(uint8_t)s[at] | ((uint32_t)(uint8_t)s[at + 1] << 8) | ((uint32_t)(uint8_t)s[at + 2] << 16) | ((uint32_t)(uint8_t)s[at + 3] << 24);
}
uint16_t le16(const std::string& s, size_t at) { return (uint16_t)((uint8_t)s[at] | ((uint8_t)s[at + 1] << 8)); }
}  // namespace

size_t WavHeaderParser::feed(const uint8_t* data, size_t len) {
    if (done_ || failed_) return 0;
    size_t used = 0;
    while (used < len && !done_ && !failed_) {
        buf_ += (char)data[used++];
        if (buf_.size() > kMaxHeader) {
            failed_ = true;
            break;
        }
        if (!step()) break;
    }
    return used;
}

bool WavHeaderParser::step() {
    if (!sawRiff_) {
        if (buf_.size() < 12) {
            if (buf_.size() >= 4 && buf_.compare(0, 4, "RIFF") != 0) failed_ = true;
            return !failed_;
        }
        if (buf_.compare(0, 4, "RIFF") != 0 || buf_.compare(8, 4, "WAVE") != 0) {
            failed_ = true;
            return false;
        }
        sawRiff_ = true;
        pos_ = 12;
        return true;
    }
    // a chunk header is 8 bytes; the chunk is complete when its size is read
    if (buf_.size() < pos_ + 8) return true;
    uint32_t size = le32(buf_, pos_ + 4);
    bool isData = buf_.compare(pos_, 4, "data") == 0;
    if (isData) {
        if (!sawFmt_) {
            failed_ = true;
            return false;
        }
        info_.dataBytes = size;
        done_ = true;
        return true;
    }
    size_t padded = (size_t)size + (size & 1);
    if (padded > kMaxHeader) {
        failed_ = true;
        return false;
    }
    if (buf_.size() < pos_ + 8 + padded) return true;
    if (buf_.compare(pos_, 4, "fmt ") == 0) {
        if (size < 16) {
            failed_ = true;
            return false;
        }
        uint16_t tag = le16(buf_, pos_ + 8);
        if (tag == 0xFFFE) {
            if (size < 40 || le16(buf_, pos_ + 8 + 24) != 1) {  // the sub format is the first two bytes of the GUID
                failed_ = true;
                return false;
            }
        } else if (tag != 1) {
            failed_ = true;
            return false;
        }
        info_.channels = le16(buf_, pos_ + 10);
        info_.sampleRate = (int)le32(buf_, pos_ + 12);
        info_.bitDepth = le16(buf_, pos_ + 22);
        if (info_.channels < 1 || info_.sampleRate < 1 || info_.bitDepth < 8) {
            failed_ = true;
            return false;
        }
        sawFmt_ = true;
    }
    pos_ += 8 + padded;
    return true;
}

}  // namespace mr
