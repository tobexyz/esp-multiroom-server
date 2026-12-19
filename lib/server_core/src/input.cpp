#include "input.h"

#include <cctype>
#include <cstdlib>

namespace mr {

namespace {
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
        if (!accept(rate > 0 ? rate : cfg_.rate, channels > 0 ? channels : 2, 16)) return;
        kind_ = Raw;
    } else if (wanted == "mp3" || type.find("mpeg") != std::string::npos || type.find("mp3") != std::string::npos) {
        kind_ = Mp3;
        mp3_.reset(new Mp3Decoder());
    } else if (wanted == "flac" || type.find("flac") != std::string::npos) {
        kind_ = Flac;
        flac_.reset(new FlacInput());
    } else if (type.find("aac") != std::string::npos || type.find("ogg") != std::string::npos || type.find("opus") != std::string::npos) {
        return fail("this audio format is not supported (" + type + ")");
    }
    // otherwise decided by the first bytes
}

bool InputPipeline::accept(int rate, int channels, int bits) {
    if (bits != 16 || channels != 2 || (rate != 44100 && rate != 48000)) {
        fail("only 16 bit stereo at 44100 or 48000 Hz can be played, not " + std::to_string(rate) + " Hz, " + std::to_string(channels) + " channels, " +
             std::to_string(bits) + " bit");
        return false;
    }
    format_.sampleRate = rate;
    format_.channels = channels;
    format_.bitDepth = bits;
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
        if (peek_.size() < 10) return;  // enough to tell WAV, MP3, FLAC and the playlists apart
        std::string startLower = lowerOf(peek_.substr(0, 10));
        if (peek_.compare(0, 4, "RIFF") == 0) {
            kind_ = Wav;
        } else if (peek_.compare(0, 4, "fLaC") == 0) {
            kind_ = Flac;
            flac_.reset(new FlacInput());
        } else if (startLower.compare(0, 7, "#extm3u") == 0 || startLower.compare(0, 9, "[playlist") == 0) {
            kind_ = Playlist;
        } else if (peek_.compare(0, 3, "ID3") == 0 || ((uint8_t)peek_[0] == 0xFF && ((uint8_t)peek_[1] & 0xE0) == 0xE0)) {
            kind_ = Mp3;  // an ID3 tag or the sync word of an MPEG audio frame
            mp3_.reset(new Mp3Decoder());
        } else {
            return fail("the format of the stream is not known (it is neither WAV, MP3 nor FLAC; name it in the settings)");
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
    if (sink_) sink_(data, len);
}

void InputPipeline::decodeMp3(const uint8_t* data, size_t len) {
    mp3_->feed(data, len, [this](const uint8_t* pcm, size_t n) {
        if (!ok()) return;
        if (!formatKnown_ && !accept(mp3_->sampleRate(), 2, 16)) return;  // the decoder gives stereo
        if (sink_) sink_(pcm, n);
    });
}

void InputPipeline::flacOut(const uint8_t* pcm, size_t n) {
    if (!ok()) return;
    if (!formatKnown_ && !accept(flac_->sampleRate(), 2, 16)) return;  // the decoder side gives stereo
    if (sink_) sink_(pcm, n);
}

void InputPipeline::decodeFlac(const uint8_t* data, size_t len) {
    flac_->feed(data, len, [this](const uint8_t* pcm, size_t n) { flacOut(pcm, n); });
    if (flac_->failed()) fail(flac_->error());
}

void InputPipeline::finish() {
    if (!ok() || kind_ != Flac || !flac_) return;
    flac_->finish([this](const uint8_t* pcm, size_t n) { flacOut(pcm, n); });
    if (flac_->failed()) fail(flac_->error());
}

}  // namespace mr
