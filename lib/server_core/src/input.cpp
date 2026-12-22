#include "input.h"

#include <cctype>
#include <cstdlib>
#include <cstring>

namespace mr {

namespace {
const size_t kMaxSniff = 16 * 1024;  // the most bytes of tag that are waited for to see what follows it
std::string lowerOf(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

/// The value of a parameter of a content type ("rate" of "audio/L16;rate=48000;channels=2"), 0 if there is none.
int parameter(const std::string& type, const char* name) {
    std::string key = std::string(name) + "=";
    size_t at = type.find(key);
    return at == std::string::npos ? 0 : atoi(type.c_str() + at + key.size());
}
}  // namespace

void InputPipeline::feed(const uint8_t* data, size_t len) {
    if (!ok()) return;
    size_t used = 0;
    if (!head_.done()) {
        used = head_.feed(data, len);
        if (head_.failed()) return fail("the answer is not HTTP");
        if (!head_.done()) return;
        onHead();
        if (!ok() || redirect()) return;
    }
    if (used < len) body(data + used, len - used);
}

void InputPipeline::onHead() {
    const HttpHead& h = head_.head();
    if (h.redirect()) return;
    if (h.status != 200) return fail("the server answered " + std::to_string(h.status) + (h.reason.empty() ? std::string() : " " + h.reason));
    useChunked_ = h.chunked();
    size_t metaint = h.icyMetaint();
    if (metaint > 0) icy_.reset(new IcyDemux(metaint));
    std::string type = lowerOf(h.contentType());
    std::string wanted = lowerOf(cfg_.format);
    std::string hint = lowerOf(cfg_.pathHint);
    hint = hint.substr(0, hint.find('?'));
    bool generic = type.empty() || type.find("text/") == 0 || type.find("octet-stream") != std::string::npos;
    bool listName = hint.size() > 4 && (hint.compare(hint.size() - 4, 4, ".m3u") == 0 || hint.compare(hint.size() - 4, 4, ".pls") == 0 ||
                                        (hint.size() > 5 && hint.compare(hint.size() - 5, 5, ".m3u8") == 0));
    if (type.find("mpegurl") != std::string::npos || type.find("scpls") != std::string::npos || type.find("pls+") != std::string::npos ||
        type.find("m3u") != std::string::npos || (generic && listName)) {
        kind_ = Playlist;
    } else if (wanted == "wav" || type.find("wav") != std::string::npos) {
        kind_ = Wav;
    } else if (wanted == "pcm" || type.find("audio/l16") != std::string::npos) {
        int rate = parameter(type, "rate");
        int channels = parameter(type, "channels");
        // audio/L16 and audio/L24 are in network byte order (RFC 3551, RFC 3190); the "pcm" of the settings is little endian like a WAV
        bool network = type.find("audio/l16") != std::string::npos || type.find("audio/l24") != std::string::npos;
        int bits = type.find("audio/l24") != std::string::npos ? 24 : 16;
        if (!accept(rate > 0 ? rate : cfg_.rate, channels > 0 ? channels : 2, bits, network)) return;
        kind_ = Raw;
    } else if (wanted == "mp3" || type.find("mpeg") != std::string::npos || type.find("mp3") != std::string::npos) {
        kind_ = Mp3;
        mp3_.reset(new Mp3Decoder());
    } else if (wanted == "flac" || type.find("flac") != std::string::npos) {
        kind_ = Flac;
        flac_.reset(new FlacInput());
    } else if (wanted == "aac" || type.find("aac") != std::string::npos) {
        kind_ = Aac;
        aac_.reset(new AacDecoder());
    } else if (type.find("ogg") != std::string::npos || type.find("opus") != std::string::npos) {
        return fail("this audio format is not supported (" + type + ")");
    }
    // otherwise decided by the first bytes
}

bool InputPipeline::accept(int rate, int channels, int bits, bool bigEndian) {
    if (channels < 1 || channels > 2) {
        fail(std::to_string(channels) + " channels cannot be played (mono and stereo can)");
        return false;
    }
    if (bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        fail(std::to_string(bits) + " bit samples cannot be played (8, 16, 24 and 32 bit can)");
        return false;
    }
    int target = Resampler::targetRate(rate);
    if (rate != target) {
        resampler_.reset(new Resampler());
        std::string why;
        if (!resampler_->init(rate, target, why)) {
            resampler_.reset();
            fail(why);
            return false;
        }
    }
    srcChannels_ = channels;
    srcBits_ = bits;
    srcBigEndian_ = bigEndian;
    format_.sampleRate = target;  // what the players get: 16 bit stereo at 44.1 or 48 kHz
    format_.channels = 2;
    format_.bitDepth = 16;
    formatKnown_ = true;
    return true;
}

void InputPipeline::body(const uint8_t* data, size_t len) {
    if (useChunked_) {
        chunked_.feed(data, len, [this](const uint8_t* p, size_t n) { afterIcy(p, n); });
        if (chunked_.failed()) fail("the chunked coding of the stream is broken");
    } else {
        afterIcy(data, len);
    }
}

void InputPipeline::afterIcy(const uint8_t* data, size_t len) {
    if (!ok()) return;
    if (icy_) icy_->feed(data, len, [this](const uint8_t* p, size_t n) { toPcm(p, n); });
    else toPcm(data, len);
}

void InputPipeline::toPcm(const uint8_t* data, size_t len) {
    if (!ok() || len == 0) return;
    if (kind_ == Undecided) {
        // the type said nothing: a WAV starts with "RIFF"; anything else is not known
        peek_.append((const char*)data, len);
        if (peek_.size() < 10) return;  // enough to tell WAV, MP3, AAC, FLAC and the playlists apart
        std::string startLower = lowerOf(peek_.substr(0, 10));
        const uint8_t* b = (const uint8_t*)peek_.data();
        if (peek_.compare(0, 4, "RIFF") == 0) {
            kind_ = Wav;
        } else if (peek_.compare(0, 4, "fLaC") == 0) {
            kind_ = Flac;
            flac_.reset(new FlacInput());
        } else if (startLower.compare(0, 7, "#extm3u") == 0 || startLower.compare(0, 9, "[playlist") == 0) {
            kind_ = Playlist;
        } else if (peek_.compare(0, 3, "ID3") == 0) {
            // a tag is in front of MP3 and of AAC (ADTS); what follows it tells which: the tag is waited for (a long one is no reason to wait: MP3 then)
            size_t tag = 10 + (((size_t)(b[6] & 0x7F) << 21) | ((size_t)(b[7] & 0x7F) << 14) | ((size_t)(b[8] & 0x7F) << 7) | (size_t)(b[9] & 0x7F)) + ((b[5] & 0x10) ? 10 : 0);
            if (tag + 2 > kMaxSniff) {
                kind_ = Mp3;
            } else if (peek_.size() < tag + 2) {
                return;
            } else {
                kind_ = AacDecoder::isSync(b + tag) ? Aac : Mp3;
            }
            if (kind_ == Mp3) mp3_.reset(new Mp3Decoder());
            else aac_.reset(new AacDecoder());
        } else if (AacDecoder::isSync(b)) {
            kind_ = Aac;  // the sync word of ADTS: 12 bits of 1 and the layer 0 (an MPEG audio frame has layer 1 to 3)
            aac_.reset(new AacDecoder());
        } else if (b[0] == 0xFF && (b[1] & 0xE0) == 0xE0) {
            kind_ = Mp3;  // the sync word of an MPEG audio frame
            mp3_.reset(new Mp3Decoder());
        } else {
            return fail("the format of the stream is not known (it is neither WAV, MP3, AAC nor FLAC; name it in the settings)");
        }
        std::string held;
        held.swap(peek_);
        data = (const uint8_t*)held.data();
        return toPcm(data, held.size());
    }
    if (kind_ == Playlist) {
        if (playlistText_.size() + len > 16 * 1024) return fail("the playlist is too long");
        playlistText_.append((const char*)data, len);
        return;
    }
    if (kind_ == Mp3) return decodeMp3(data, len);
    if (kind_ == Aac) return decodeAac(data, len);
    if (kind_ == Flac) return decodeFlac(data, len);
    if (kind_ == Wav && !formatKnown_) {
        size_t used = wav_.feed(data, len);
        if (wav_.failed()) return fail("the WAV header is not PCM or is damaged");
        if (!wav_.done()) return;
        const WavInfo& w = wav_.info();
        if (!accept(w.sampleRate, w.channels, w.bitDepth)) return;
        data += used;
        len -= used;
        if (len == 0) return;
    }
    emitPcm(data, len);
}

void InputPipeline::decodeMp3(const uint8_t* data, size_t len) {
    mp3_->feed(data, len, [this](const uint8_t* pcm, size_t n) {
        if (!ok()) return;
        if (!formatKnown_ && !accept(mp3_->sampleRate(), 2, 16)) return;  // the decoder gives stereo
        emitDecoded(pcm, n);
    });
}

void InputPipeline::decodeAac(const uint8_t* data, size_t len) {
    auto decode = [this, data, len]() {
        aac_->feed(data, len, [this](const uint8_t* pcm, size_t n) {
            if (!ok()) return;
            if (!formatKnown_ && !accept(aac_->sampleRate(), 2, 16)) return;  // the decoder gives stereo
            emitDecoded(pcm, n);
        });
    };
    if (!heavy_) decode();
    else if (!heavy_(decode)) return fail("not enough memory for the AAC decoder (it needs a stack of 36 KB in one piece)");
    if (aac_->unsupported()) fail("this AAC stream has more channels than the 5.1 that can be mixed down to stereo");
}

void InputPipeline::flacOut(const uint8_t* pcm, size_t n) {
    if (!ok()) return;
    if (!formatKnown_ && !accept(flac_->sampleRate(), 2, 16)) return;  // the decoder side gives stereo and 16 bit
    emitDecoded(pcm, n);
}

void InputPipeline::decodeFlac(const uint8_t* data, size_t len) {
    flac_->feed(data, len, [this](const uint8_t* pcm, size_t n) { flacOut(pcm, n); });
    if (flac_->failed()) fail(flac_->error());
}

void InputPipeline::finish() {
    if (!ok() || finished_) return;
    finished_ = true;
    if (kind_ == Flac && flac_) {
        flac_->finish([this](const uint8_t* pcm, size_t n) { flacOut(pcm, n); });
        if (flac_->failed()) return fail(flac_->error());
    }
    if (resampler_ && ok()) {
        std::vector<int16_t> tail;
        resampler_->finish(tail);
        if (!tail.empty() && sink_) sink_((const uint8_t*)tail.data(), tail.size() * 2);
    }
}

/// The output of a decoder (stereo, 16 bit, little endian in memory): converted to the rate of the group if it has to be.
void InputPipeline::emitDecoded(const uint8_t* pcm, size_t n) {
    if (!resampler_) {
        if (sink_) sink_(pcm, n);
        return;
    }
    std::vector<int16_t> in(n / 2);
    memcpy(in.data(), pcm, in.size() * 2);
    emitStereo16(in.data(), in.size() / 2);
}

void InputPipeline::emitStereo16(const int16_t* samples, size_t frames) {
    if (frames == 0) return;
    if (!resampler_) {
        if (sink_) sink_((const uint8_t*)samples, frames * 4);
        return;
    }
    std::vector<int16_t> out;
    resampler_->process(samples, frames, out);
    if (!out.empty() && sink_) sink_((const uint8_t*)out.data(), out.size() * 2);
}

/// PCM of a WAV or of the network: any depth of 8 to 32 bit, mono or stereo, made 16 bit stereo (and converted to the rate of the group).
void InputPipeline::emitPcm(const uint8_t* data, size_t len) {
    if (len == 0) return;
    if (srcBits_ == 16 && srcChannels_ == 2 && !srcBigEndian_ && !resampler_) {
        if (sink_) sink_(data, len);
        return;
    }
    const size_t bytes = (size_t)(srcBits_ / 8);
    const size_t frameBytes = bytes * (size_t)srcChannels_;
    carry_.append((const char*)data, len);
    size_t frames = carry_.size() / frameBytes;
    std::vector<int16_t> stereo(frames * 2);
    const uint8_t* p = (const uint8_t*)carry_.data();
    for (size_t f = 0; f < frames; f++) {
        int16_t v[2] = {0, 0};
        for (int c = 0; c < srcChannels_; c++) {
            const uint8_t* q = p + f * frameBytes + (size_t)c * bytes;
            int32_t s;
            if (srcBits_ == 8) {
                s = ((int)q[0] - 128) * 256;
            } else if (srcBits_ == 16) {
                s = srcBigEndian_ ? (int16_t)((q[0] << 8) | q[1]) : (int16_t)(q[0] | (q[1] << 8));
            } else if (srcBits_ == 24) {
                int32_t w = srcBigEndian_ ? ((int32_t)q[0] << 16) | (q[1] << 8) | q[2] : ((int32_t)q[2] << 16) | (q[1] << 8) | q[0];
                if (w & 0x800000) w -= 0x1000000;
                s = (w + 128) >> 8;
            } else {
                uint32_t u = srcBigEndian_ ? ((uint32_t)q[0] << 24) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 8) | q[3]
                                           : ((uint32_t)q[3] << 24) | ((uint32_t)q[2] << 16) | ((uint32_t)q[1] << 8) | q[0];
                s = (int32_t)(((int64_t)(int32_t)u + 0x8000) >> 16);
            }
            v[c] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        stereo[f * 2] = v[0];
        stereo[f * 2 + 1] = srcChannels_ == 2 ? v[1] : v[0];
    }
    carry_.erase(0, frames * frameBytes);
    emitStereo16(stereo.data(), frames);
}

}  // namespace mr
