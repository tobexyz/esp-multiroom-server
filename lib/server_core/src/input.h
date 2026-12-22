// The input of the server: the bytes of the HTTP response of an audio stream become PCM. The layers: the head of the response, the chunked transfer coding, the ICY
// metadata (the title), the WAV header, then PCM. Only 16 bit stereo PCM at 44.1 or 48 kHz goes on (what the players of the first version take); anything else is
// refused with the reason. No sockets: the owner gives the bytes it read.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "flac_input.h"
#include "http.h"
#include "icy.h"
#include "aac_decoder.h"
#include "mp3_decoder.h"
#include "playlist.h"
#include "resampler.h"
#include "role_player.h"
#include "wav.h"

namespace mr {

class InputPipeline {
public:
    struct Config {
        std::string format = "auto";  // auto (from the content type, then from the start of the stream), wav, pcm
        int rate = 44100;             // the rate of raw PCM that names none
        std::string pathHint;         // the path of the address (".m3u", ".pls" name a playlist when the type says nothing)
    };
    typedef std::function<void(const uint8_t*, size_t)> Sink;

    InputPipeline() {}
    explicit InputPipeline(const Config& config) : cfg_(config) {}

    void setSink(const Sink& sink) { sink_ = sink; }
    /// A hook that runs the AAC decoder, which needs a stack of about 36 KB (the firmware runs it on a task of that size that exists only while an AAC stream plays, so that
    /// the input task, which exists always, can stay small). It runs the function and returns true, or returns false when it cannot (no memory): the input then fails. Without a hook
    /// the decoder runs where feed() is called.
    typedef std::function<bool(const std::function<void()>&)> Heavy;
    void setHeavy(const Heavy& heavy) { heavy_ = heavy; }
    void feed(const uint8_t* data, size_t len);
    /// The stream ended: what a decoder or the resampler still holds (the last FLAC frame, the tail of the filter) comes out.
    void finish();

    bool ok() const { return error_.empty(); }
    const std::string& error() const { return error_; }
    bool headReady() const { return head_.done(); }
    const HttpHead& head() const { return head_.head(); }
    bool redirect() const { return head_.done() && head_.head().redirect(); }
    std::string location() const { return head_.head().location(); }
    /// The answer is a playlist (M3U or PLS): nothing is played; {@link #playlist()} names the streams (when the whole answer was read)
    bool isPlaylist() const { return kind_ == Playlist; }
    PlaylistResult playlist() const { return parsePlaylist(playlistText_); }
    /// What the stream is, for the log: "wav", "pcm", "mp3", "aac", "flac", "list", or "?" while it is not known.
    const char* kindName() const {
        switch (kind_) {
            case Wav: return "wav";
            case Raw: return "pcm";
            case Mp3: return "mp3";
            case Aac: return "aac";
            case Flac: return "flac";
            case Playlist: return "list";
            default: return "?";
        }
    }
    bool formatKnown() const { return formatKnown_; }
    const sp::PcmFormat& format() const { return format_; }
    const std::string& title() const { return icy_ ? icy_->title() : empty_; }
    bool takeTitleChanged() { return icy_ && icy_->takeTitleChanged(); }
    /// The name the station gave (icy-name), if any.
    std::string stationName() const { return head_.done() ? head_.head().header("icy-name") : std::string(); }

private:
    enum Kind { Undecided, Wav, Raw, Mp3, Aac, Flac, Playlist };
    void onHead();
    void body(const uint8_t* data, size_t len);
    void afterIcy(const uint8_t* data, size_t len);
    void toPcm(const uint8_t* data, size_t len);
    void decodeMp3(const uint8_t* data, size_t len);
    void decodeAac(const uint8_t* data, size_t len);
    void decodeFlac(const uint8_t* data, size_t len);
    void flacOut(const uint8_t* pcm, size_t n);
    bool accept(int rate, int channels, int bits, bool bigEndian = false);
    void emitPcm(const uint8_t* data, size_t len);      // WAV and raw PCM: any depth, mono or stereo
    void emitStereo16(const int16_t* samples, size_t frames);
    void emitDecoded(const uint8_t* pcm, size_t n);     // the output of a decoder: stereo 16 bit
    void fail(const std::string& why) {
        if (error_.empty()) error_ = why;
    }

    Config cfg_;
    Sink sink_;
    Heavy heavy_;
    HttpHeadParser head_;
    ChunkedDecoder chunked_;
    bool useChunked_ = false;
    std::unique_ptr<IcyDemux> icy_;
    WavHeaderParser wav_;
    std::unique_ptr<Mp3Decoder> mp3_;
    std::unique_ptr<AacDecoder> aac_;
    std::unique_ptr<FlacInput> flac_;
    std::unique_ptr<Resampler> resampler_;  // when the rate of the stream is not 44.1 or 48 kHz
    int srcChannels_ = 2;
    int srcBits_ = 16;
    bool srcBigEndian_ = false;
    std::string carry_;  // the bytes of a frame that the last piece cut
    bool finished_ = false;
    std::string playlistText_;
    std::string peek_;  // the first bytes of the body while the kind of the stream is not known
    Kind kind_ = Undecided;
    bool formatKnown_ = false;
    sp::PcmFormat format_;
    std::string error_;
    std::string empty_;
};

}  // namespace mr
