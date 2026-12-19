#include "settings.h"

#include "http.h"

namespace mr {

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
    *this = next;
    return true;
}

sp::Json Settings::toJson(bool secrets) const {
    sp::Json j = sp::Json::object();
    j.set("deviceName", sp::Json::string(deviceName));
    if (secrets) j.set("webPassword", sp::Json::string(webPassword));
    else j.set("hasPassword", sp::Json::boolean(!webPassword.empty()));
    j.set("inputUrl", sp::Json::string(inputUrl));
    j.set("localOutput", sp::Json::boolean(localOutput));
    j.set("output", sp::Json::string(output));
    j.set("volume", sp::Json::integer(volume));
    j.set("muted", sp::Json::boolean(muted));
    j.set("outputDelayMs", sp::Json::integer(outputDelayMs));
    return j;
}

}  // namespace mr
