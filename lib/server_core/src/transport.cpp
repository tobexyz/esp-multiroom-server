#include "transport.h"

#include <cctype>
#include <cstdlib>

namespace mr {

namespace {
std::string lastPart(const std::string& uri) {
    std::string path = uri.substr(0, uri.find_first_of("?#"));
    size_t slash = path.rfind('/');
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    // %20 and the other escapes of the address
    std::string out;
    for (size_t i = 0; i < name.size(); i++) {
        if (name[i] == '%' && i + 2 < name.size() + 0 && isxdigit((unsigned char)name[i + 1]) && isxdigit((unsigned char)name[i + 2])) {
            out += (char)strtol(name.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else {
            out += name[i];
        }
    }
    return out;
}
}  // namespace

const char* Transport::stateName() const {
    switch (state_) {
        case State::NoMedia: return "NO_MEDIA_PRESENT";
        case State::Stopped: return "STOPPED";
        case State::Playing: return "PLAYING";
        case State::Paused: return "PAUSED_PLAYBACK";
    }
    return "STOPPED";
}

std::string Transport::actions() const {
    switch (state_) {
        case State::NoMedia: return "";
        case State::Stopped: return "Play";
        case State::Playing: return "Pause,Stop";
        case State::Paused: return "Play,Stop";
    }
    return "";
}

AvtState Transport::avtState() const {
    AvtState s;
    s.transportState = stateName();
    s.status = status();
    s.uri = uri_;
    s.metadata = metadata_;
    s.durationText = formatUpnpTime(durationSeconds_);
    s.actions = actions();
    return s;
}

int Transport::setUri(const std::string& uri, const std::string& metadata) {
    if (!uri.empty() && uri.compare(0, 7, "http://") != 0 && uri.compare(0, 8, "https://") != 0) return 716;  // resource not found: only http and https are read
    if (state_ == State::Playing || state_ == State::Paused) out_.stop();
    uri_ = uri;
    metadata_ = metadata;
    error_ = false;
    errorText_.clear();
    DidlInfo d;
    bool haveDidl = parseDidl(metadata, d);
    durationSeconds_ = haveDidl ? d.durationSeconds : -1;
    title_ = haveDidl && !d.title.empty() ? d.title : lastPart(uri);
    state_ = uri.empty() ? State::NoMedia : State::Stopped;
    changed();
    return 0;
}

int Transport::play(const std::string& speed) {
    if (!speed.empty() && speed != "1") return 717;  // play speed not supported
    if (state_ == State::NoMedia) return 701;
    if (state_ == State::Playing) return 0;
    if (state_ == State::Paused && out_.resume()) {
        state_ = State::Playing;
        changed();
        return 0;
    }
    if (!out_.play(uri_, title_)) return 501;  // action failed
    error_ = false;
    errorText_.clear();
    state_ = State::Playing;
    changed();
    return 0;
}

int Transport::pause() {
    if (state_ != State::Playing) return 701;
    out_.pause();
    state_ = State::Paused;
    changed();
    return 0;
}

int Transport::stop() {
    if (state_ == State::NoMedia) return 0;
    if (state_ == State::Playing || state_ == State::Paused) {
        out_.stop();
        state_ = State::Stopped;
        changed();
    }
    return 0;
}

void Transport::onEnded() {
    if (state_ != State::Playing) return;
    state_ = State::Stopped;
    changed();
}

void Transport::onError(const std::string& text) {
    if (state_ != State::Playing && state_ != State::Paused) return;
    state_ = State::Stopped;
    error_ = true;
    errorText_ = text;
    changed();
}

}  // namespace mr
