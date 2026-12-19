#include "mp3_decoder.h"

#include <cstring>

#define MINIMP3_ONLY_MP3
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"  // third_party/minimp3 (a submodule); the include path comes from CMakeLists.txt and platformio.ini

namespace mr {

namespace {
const size_t kMaxBuffer = 16 * 1024;  // more than this without a frame in it: it is junk
// minimp3 resets itself (and loses the bit reservoir, a click) when the header of the NEXT frame is not in the bytes it gets; a frame is at most about 1.7 KB, so
// a frame is only decoded when more than two frames of bytes are there. The cost is the delay of 3 KB of the stream (0.2 s at 128 kbit/s).
const size_t kLookahead = 3 * 1024;
}

struct Mp3Decoder::Impl {
    mp3dec_t dec;
    int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    int16_t stereo[MINIMP3_MAX_SAMPLES_PER_FRAME];
};

Mp3Decoder::Mp3Decoder() : impl_(new Impl) {
    mp3dec_init(&impl_->dec);
    buf_.reserve(kMaxBuffer + 2048);
}

Mp3Decoder::~Mp3Decoder() {}

void Mp3Decoder::feed(const uint8_t* data, size_t len, const Sink& out) {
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
        if (have < kLookahead) break;
        mp3dec_frame_info_t info;
        int samples = mp3dec_decode_frame(&impl_->dec, &buf_[pos], (int)have, impl_->pcm, &info);
        if (info.frame_bytes == 0) {
            // no frame in what there is: wait for more, unless that is a lot
            if (have > kMaxBuffer) {
                pos += have - kMaxBuffer / 2;
                skipped_ += have - kMaxBuffer / 2;
            }
            break;
        }
        if (samples > 0) {
            rate_ = info.hz;
            channels_ = info.channels;
            frames_++;
            if (info.channels == 2) {
                out((const uint8_t*)impl_->pcm, (size_t)samples * 4);
            } else {
                for (int i = 0; i < samples; i++) {
                    impl_->stereo[2 * i] = impl_->pcm[i];
                    impl_->stereo[2 * i + 1] = impl_->pcm[i];
                }
                out((const uint8_t*)impl_->stereo, (size_t)samples * 4);
            }
        } else {
            skipped_ += (uint64_t)info.frame_bytes;  // junk or a frame without audio
        }
        pos += (size_t)info.frame_bytes;
    }
    if (pos > 0) buf_.erase(buf_.begin(), buf_.begin() + (long)pos);
}

}  // namespace mr
