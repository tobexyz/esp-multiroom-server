#include "aac_decoder.h"

#include <cstring>

#include "neaacdec.h"  // third_party/faad2/include (a submodule); the include path comes from CMakeLists.txt and tools/faad2_build.py

namespace mr {

namespace {
const size_t kMaxBuffer = 16 * 1024;  // more than this without a frame in it: it is junk (a frame is at most 8191 bytes)
const size_t kHeaderSize = 7;
const size_t kMaxFrame = 8191;  // the frame length of ADTS has 13 bits

bool isSync(const uint8_t* p) { return AacDecoder::isSync(p); }

/// The length of the ADTS frame that starts at p (7 bytes there), 0 if the header cannot be one.
size_t frameLength(const uint8_t* p) {
    if (!isSync(p)) return 0;
    int rateIndex = (p[2] >> 2) & 0x0F;
    if (rateIndex >= 13) return 0;  // 13 to 15 are no rates
    size_t len = ((size_t)(p[3] & 0x03) << 11) | ((size_t)p[4] << 3) | (size_t)(p[5] >> 5);
    size_t header = (p[1] & 1) ? kHeaderSize : kHeaderSize + 2;  // the CRC of 2 bytes is there when protection_absent is 0
    return len >= header ? len : 0;
}
}  // namespace

struct AacDecoder::Impl {
    NeAACDecHandle dec = nullptr;
    int16_t stereo[2 * 2048];  // a frame of mono made stereo: 1024 samples, 2048 with SBR
    ~Impl() {
        if (dec) NeAACDecClose(dec);
    }
};

AacDecoder::AacDecoder() : impl_(new Impl) { buf_.reserve(kMaxBuffer + 2048); }

AacDecoder::~AacDecoder() {}

bool AacDecoder::open(const uint8_t* frame, size_t len) {
    NeAACDecHandle h = NeAACDecOpen();
    if (!h) return false;
    NeAACDecConfigurationPtr cfg = NeAACDecGetCurrentConfiguration(h);
    cfg->outputFormat = FAAD_FMT_16BIT;
    cfg->downMatrix = 1;  // 5.1 to stereo
    cfg->defObjectType = LC;
    cfg->dontUpSampleImplicitSBR = 0;
    NeAACDecSetConfiguration(h, cfg);
    unsigned long rate = 0;
    unsigned char ch = 0;
    if (NeAACDecInit(h, (unsigned char*)frame, (unsigned long)len, &rate, &ch) < 0) {
        NeAACDecClose(h);
        return false;
    }
    impl_->dec = h;
    channels_ = ch;
    return true;
}

void AacDecoder::feed(const uint8_t* data, size_t len, const Sink& out) {
    if (unsupported_) return;
    // the bytes of a tag that was announced come first
    if (id3Left_ > 0) {
        size_t n = len < id3Left_ ? len : id3Left_;
        id3Left_ -= n;
        skipped_ += n;
        data += n;
        len -= n;
    }
    buf_.insert(buf_.end(), data, data + len);
    size_t pos = 0;
    while (true) {
        size_t have = buf_.size() - pos;
        if (have >= 10 && memcmp(&buf_[pos], "ID3", 3) == 0 && frames_ == 0) {
            // an ID3v2 tag: 10 bytes of header, the size as 4 synchsafe bytes, a footer of 10 bytes if the flag says so
            size_t size = ((size_t)(buf_[pos + 6] & 0x7F) << 21) | ((size_t)(buf_[pos + 7] & 0x7F) << 14) | ((size_t)(buf_[pos + 8] & 0x7F) << 7) |
                          (size_t)(buf_[pos + 9] & 0x7F);
            size_t total = 10 + size + ((buf_[pos + 5] & 0x10) ? 10 : 0);
            size_t here = total < have ? total : have;
            pos += here;
            skipped_ += here;
            id3Left_ = total - here;
            if (id3Left_ > 0) break;
            continue;
        }
        if (have < kHeaderSize + 2) break;
        const uint8_t* p = &buf_[pos];
        size_t flen = frameLength(p);
        if (flen == 0) {
            pos++;  // not a header: look at the next byte
            skipped_++;
            continue;
        }
        // the frame is taken when the header of the next one is there too: a header that is only a chance in the audio of another kind of stream has none after it
        if (have < flen + 2) {
            if (flen + 2 > kMaxBuffer) {
                pos++;
                skipped_++;
                continue;
            }
            break;
        }
        if (!isSync(p + flen)) {
            pos++;
            skipped_++;
            continue;
        }
        if (!impl_->dec && !open(p, flen)) {
            pos += flen;
            skipped_ += flen;
            continue;
        }
        NeAACDecFrameInfo info;
        memset(&info, 0, sizeof(info));
        void* pcm = NeAACDecDecode(impl_->dec, &info, (unsigned char*)p, (unsigned long)flen);
        size_t used = flen;
        if (info.error != 0 || !pcm || info.samples == 0) {
            skipped_ += used;  // a damaged frame, or one without audio
            pos += used;
            continue;
        }
        int rate = (int)info.samplerate;
        if (info.channels > 2) {
            unsupported_ = true;  // a layout that cannot be mixed down here
            buf_.clear();
            return;
        }
        if (rate_ == 0) rate_ = rate;
        if (rate != rate_) {
            skipped_ += used;  // the rate of the stream changed: what the players were told stays (a frame of another rate would play at a wrong speed)
            pos += used;
            continue;
        }
        frames_++;
        size_t samples = (size_t)info.samples / (info.channels ? info.channels : 1);  // per channel
        if (info.channels == 2) {
            out((const uint8_t*)pcm, samples * 4);
        } else {
            if (samples > 2048) samples = 2048;
            const int16_t* mono = (const int16_t*)pcm;
            for (size_t i = 0; i < samples; i++) {
                impl_->stereo[2 * i] = mono[i];
                impl_->stereo[2 * i + 1] = mono[i];
            }
            out((const uint8_t*)impl_->stereo, samples * 4);
        }
        pos += used;
    }
    if (pos > 0) buf_.erase(buf_.begin(), buf_.begin() + (long)pos);
    if (buf_.size() > kMaxBuffer) {
        // nothing in this much was a frame
        size_t drop = buf_.size() - kMaxBuffer / 2;
        skipped_ += drop;
        buf_.erase(buf_.begin(), buf_.begin() + (long)drop);
    }
}

}  // namespace mr
