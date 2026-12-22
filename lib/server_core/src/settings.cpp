#include "settings.h"

#include "http.h"

namespace mr {

namespace {
/// The characters of UTF-8 text (the bytes that do not continue one).
size_t characters(const std::string& text) {
    size_t n = 0;
    for (unsigned char c : text) n += (c & 0xC0) != 0x80;
    return n;
}
}  // namespace

bool Settings::validOutput(const std::string& o) { return o == "speaker" || o == "headphone" || o == "line"; }

bool Settings::apply(const sp::Json& patch, std::string* error) {
    auto fail = [&](const char* text) {
        if (error != nullptr) *error = text;
        return false;
    };
    if (!patch.isObject()) return fail("not an object");
    Settings next = *this;
    const sp::Json* v;
    if ((v = patch.get("deviceName")) != nullptr) {
        if (!v->isString() || v->asString().empty() || v->asString().size() > 32) return fail("the name must have 1 to 32 characters");
        next.deviceName = v->asString();
    }
    if ((v = patch.get("webPassword")) != nullptr) {
        if (!v->isString() || v->asString().size() > 64) return fail("the password must have at most 64 characters");
        next.webPassword = v->asString();
    }
    if ((v = patch.get("dlna")) != nullptr) {
        if (!v->isBool()) return fail("dlna must be true or false");
        next.dlna = v->asBool();
    }
    if ((v = patch.get("controller")) != nullptr) {
        if (!v->isBool()) return fail("controller must be true or false");
        next.controller = v->asBool();
    }
    if ((v = patch.get("httpsInsecure")) != nullptr) {
        if (!v->isBool()) return fail("httpsInsecure must be true or false");
        next.httpsInsecure = v->asBool();
    }
    if ((v = patch.get("inputUrl")) != nullptr) {
        if (!v->isString()) return fail("the address must be text");
        if (!v->asString().empty()) {
            Url u;
            std::string why;
            if (!u.parse(v->asString(), &why)) {
                if (error != nullptr) *error = why;
                return false;
            }
        }
        next.inputUrl = v->asString();
    }
    if ((v = patch.get("players")) != nullptr) {
        if (!v->isArray() || v->size() > 8) return fail("players must be a list of at most 8 names");
        std::vector<std::string> list;
        for (size_t i = 0; i < v->size(); i++) {
            const sp::Json& item = v->at(i);
            if (!item.isString() || item.asString().empty() || item.asString().size() > 63) return fail("a player name must have 1 to 63 characters");
            for (const std::string& other : list) {
                if (other == item.asString()) return fail("a player is named twice");
            }
            list.push_back(item.asString());
        }
        next.players = list;
    }
    if ((v = patch.get("manualPlayers")) != nullptr) {
        if (!v->isArray() || v->size() > 8) return fail("manualPlayers must be a list of at most 8 players");
        std::vector<ManualPlayer> list;
        for (size_t i = 0; i < v->size(); i++) {
            const sp::Json& item = v->at(i);
            ManualPlayer m;
            const sp::Json* id = item.isObject() ? item.get("id") : nullptr;
            const sp::Json* host = item.isObject() ? item.get("host") : nullptr;
            const sp::Json* port = item.isObject() ? item.get("port") : nullptr;
            const sp::Json* path = item.isObject() ? item.get("path") : nullptr;
            const sp::Json* name = item.isObject() ? item.get("name") : nullptr;
            if (id == nullptr || !id->isString() || id->asString().empty() || id->asString().size() > 63) return fail("the id of a manual player must have 1 to 63 characters");
            if (host == nullptr || !host->isString() || host->asString().empty() || host->asString().size() > 255) return fail("the host of a manual player must have 1 to 255 characters");
            if (port == nullptr || !port->isInt() || port->asInt() < 1 || port->asInt() > 65535) return fail("the port of a manual player must be 1 to 65535");
            if (path != nullptr && (!path->isString() || path->asString().empty() || path->asString()[0] != '/' || path->asString().size() > 255)) {
                return fail("the path of a manual player must start with / and have at most 255 characters");
            }
            if (name != nullptr && (!name->isString() || name->asString().size() > 64)) return fail("the name of a manual player must have at most 64 characters");
            m.id = id->asString();
            m.host = host->asString();
            m.port = (int)port->asInt();
            if (path != nullptr) m.path = path->asString();
            if (name != nullptr) m.name = name->asString();
            for (const ManualPlayer& other : list) {
                if (other.id == m.id) return fail("a manual player is there twice");
            }
            list.push_back(m);
        }
        next.manualPlayers = list;
    }
    if ((v = patch.get("playerDelays")) != nullptr) {
        if (!v->isObject() || v->size() > 8) return fail("playerDelays must be an object of at most 8 players");
        std::map<std::string, int> delays;
        for (size_t i = 0; i < v->size(); i++) {
            const std::string& key = v->keyAt(i);
            const sp::Json& d = v->valueAt(i);
            if (key.empty() || key.size() > 63) return fail("a player id must have 1 to 63 characters");
            if (!d.isInt() || d.asInt() < 0 || d.asInt() > 5000) return fail("the delay of a player must be 0 to 5000 ms");
            delays[key] = (int)d.asInt();
        }
        if (delays.size() > 8) return fail("playerDelays must be an object of at most 8 players");
        next.playerDelays = delays;
    }
    if ((v = patch.get("bufferMs")) != nullptr) {
        if (!v->isInt() || v->asInt() < kBufferMinMs || v->asInt() > kBufferMaxMs) return fail("the buffer must be 200 to 3000 ms");
        next.bufferMs = (int)v->asInt();
    }
    if ((v = patch.get("visualizer")) != nullptr) {
        if (!v->isBool()) return fail("visualizer must be true or false");
        next.visualizer = v->asBool();
    }
    if ((v = patch.get("flac")) != nullptr) {
        if (!v->isBool()) return fail("flac must be true or false");
        next.flac = v->asBool();
    }
    if ((v = patch.get("stations")) != nullptr) {
        if (!v->isArray() || v->size() > kMaxStations) return fail("stations must be a list of at most 20 stations");
        std::vector<Station> list;
        for (size_t i = 0; i < v->size(); i++) {
            const sp::Json& item = v->at(i);
            const sp::Json* name = item.isObject() ? item.get("name") : nullptr;
            const sp::Json* url = item.isObject() ? item.get("url") : nullptr;
            if (name == nullptr || !name->isString() || name->asString().empty() || characters(name->asString()) > 48 || name->asString().size() > 192) return fail("the name of a station must have 1 to 48 characters");
            for (char c : name->asString()) {
                if ((unsigned char)c < 0x20 || c == 0x7F) return fail("the name of a station may not have control characters");
            }
            if (url == nullptr || !url->isString() || url->asString().empty() || url->asString().size() > 300) return fail("the address of a station must have 1 to 300 characters");
            Url parsed;
            std::string why;
            if (!parsed.parse(url->asString(), &why)) return fail(("the address of a station is not an http:// or https:// address: " + why).c_str());
            for (const Station& other : list) {
                if (other.url == url->asString()) return fail("a station is there twice (the same address)");
            }
            list.push_back(Station{name->asString(), url->asString()});
        }
        next.stations = list;
    }
    if ((v = patch.get("autoplay")) != nullptr) {
        if (!v->isBool()) return fail("autoplay must be true or false");
        next.autoplay = v->asBool();
    }
    if ((v = patch.get("localOutput")) != nullptr) {
        if (!v->isBool()) return fail("localOutput must be true or false");
        next.localOutput = v->asBool();
    }
    if ((v = patch.get("output")) != nullptr) {
        if (!v->isString() || !validOutput(v->asString())) return fail("output must be speaker, headphone or line");
        next.output = v->asString();
    }
    if ((v = patch.get("volume")) != nullptr) {
        if (!v->isInt() || v->asInt() < 0 || v->asInt() > 100) return fail("the volume must be 0 to 100");
        next.volume = (int)v->asInt();
    }
    if ((v = patch.get("muted")) != nullptr) {
        if (!v->isBool()) return fail("muted must be true or false");
        next.muted = v->asBool();
    }
    if ((v = patch.get("outputDelayMs")) != nullptr) {
        if (!v->isInt() || v->asInt() < 0 || v->asInt() > 5000) return fail("the output delay must be 0 to 5000 ms");
        next.outputDelayMs = (int)v->asInt();
    }
    // an address belongs to a player of the group: when the player leaves, the address goes
    std::vector<ManualPlayer> kept;
    for (const ManualPlayer& m : next.manualPlayers) {
        for (const std::string& id : next.players) {
            if (id == m.id) {
                kept.push_back(m);
                break;
            }
        }
    }
    next.manualPlayers = kept;
    *this = next;
    return true;
}

sp::Json Settings::toJson(bool secrets, bool withStations) const {
    sp::Json j = sp::Json::object();
    j.set("deviceName", sp::Json::string(deviceName));
    if (secrets) j.set("webPassword", sp::Json::string(webPassword));
    else j.set("hasPassword", sp::Json::boolean(!webPassword.empty()));
    j.set("controller", sp::Json::boolean(controller));
    j.set("dlna", sp::Json::boolean(dlna));
    j.set("httpsInsecure", sp::Json::boolean(httpsInsecure));
    j.set("inputUrl", sp::Json::string(inputUrl));
    sp::Json list = sp::Json::array();
    for (const std::string& id : players) list.push(sp::Json::string(id));
    j.set("players", list);
    sp::Json manual = sp::Json::array();
    for (const ManualPlayer& m : manualPlayers) {
        sp::Json e = sp::Json::object();
        e.set("id", sp::Json::string(m.id));
        e.set("host", sp::Json::string(m.host));
        e.set("port", sp::Json::integer(m.port));
        e.set("path", sp::Json::string(m.path));
        if (!m.name.empty()) e.set("name", sp::Json::string(m.name));
        manual.push(e);
    }
    j.set("manualPlayers", manual);
    sp::Json delays = sp::Json::object();
    for (const auto& d : playerDelays) delays.set(d.first.c_str(), sp::Json::integer(d.second));
    j.set("playerDelays", delays);
    j.set("bufferMs", sp::Json::integer(bufferMs));
    j.set("visualizer", sp::Json::boolean(visualizer));
    j.set("flac", sp::Json::boolean(flac));
    j.set("autoplay", sp::Json::boolean(autoplay));
    if (withStations) {
        sp::Json list = sp::Json::array();
        for (const Station& st : stations) {
            sp::Json e = sp::Json::object();
            e.set("name", sp::Json::string(st.name));
            e.set("url", sp::Json::string(st.url));
            list.push(e);
        }
        j.set("stations", list);
    }
    j.set("localOutput", sp::Json::boolean(localOutput));
    j.set("output", sp::Json::string(output));
    j.set("volume", sp::Json::integer(volume));
    j.set("muted", sp::Json::boolean(muted));
    j.set("outputDelayMs", sp::Json::integer(outputDelayMs));
    return j;
}

bool shouldAutoplay(const Settings& settings, bool onNetwork, bool alreadyStarted) {
    return settings.autoplay && !settings.inputUrl.empty() && onNetwork && !alreadyStarted;
}

}  // namespace mr
