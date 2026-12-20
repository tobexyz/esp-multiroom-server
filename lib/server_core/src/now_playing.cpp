#include "now_playing.h"

namespace mr {

namespace {
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return std::string();
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
}  // namespace

NowPlaying splitStreamTitle(const std::string& text) {
    std::string t = trim(text);
    static const char* const kSeparators[] = {" - ", " \xE2\x80\x93 "};
    size_t at = std::string::npos, len = 0;
    for (const char* sep : kSeparators) {
        size_t p = t.find(sep);
        if (p != std::string::npos && p < at) {
            at = p;
            len = std::char_traits<char>::length(sep);
        }
    }
    NowPlaying out;
    if (at != std::string::npos) {
        std::string artist = trim(t.substr(0, at)), title = trim(t.substr(at + len));
        if (!artist.empty() && !title.empty()) {
            out.artist = artist;
            out.title = title;
            return out;
        }
    }
    out.title = t;
    return out;
}

sp::TrackMetadata trackMetadata(const NowPlayingInput& in) {
    sp::TrackMetadata m;
    bool shown = in.state == "playing" || in.state == "reconnecting" || in.state == "connecting";
    if (!shown) return m;
    if (in.streamTitle) {
        NowPlaying n = splitStreamTitle(in.title);
        m.title = n.title;
        m.artist = n.artist;
    } else {
        m.title = in.title;
    }
    m.album = in.station;
    if (in.state == "playing") {
        m.hasProgress = true;
        m.progressMs = (int64_t)in.positionSeconds * 1000;
        m.durationMs = 0;
        m.speedMilli = in.paused ? 0 : 1000;
    }
    return m;
}

}  // namespace mr
