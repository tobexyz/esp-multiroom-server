#include "renderer_control.h"

#include <cstdlib>

namespace mr {

namespace {
using Args = std::map<std::string, std::string>;

RendererControl::Result fail(int code) {
    RendererControl::Result r;
    r.code = code;
    r.text = RendererControl::errorText(code);
    return r;
}

RendererControl::Result ok(SoapArgs out = SoapArgs()) {
    RendererControl::Result r;
    r.ok = true;
    r.out = out;
    return r;
}

bool has(const Args& a, const char* k) { return a.count(k) != 0; }
std::string get(const Args& a, const char* k) {
    auto it = a.find(k);
    return it == a.end() ? std::string() : it->second;
}

bool parseInt(const std::string& s, int& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    long v = strtol(s.c_str(), &end, 10);
    if (*end != '\0') return false;
    out = (int)v;
    return true;
}

bool parseBool(const std::string& s, bool& out) {
    if (s == "1" || s == "true" || s == "TRUE" || s == "yes") out = true;
    else if (s == "0" || s == "false" || s == "FALSE" || s == "no") out = false;
    else return false;
    return true;
}
}  // namespace

const char* RendererControl::errorText(int code) {
    switch (code) {
        case 401: return "Invalid Action";
        case 402: return "Invalid Args";
        case 501: return "Action Failed";
        case 601: return "Argument Value Out of Range";
        case 701: return "Transition not available";
        case 702: return "Invalid InstanceID";
        case 706: return "Invalid connection reference";
        case 710: return "Seek mode not supported";
        case 716: return "Resource not found";
        case 717: return "Play speed not supported";
        case 718: return "Invalid InstanceID";
        default: return "Error";
    }
}

RendererControl::Result RendererControl::call(const std::string& service, const std::string& action, const Args& args) {
    if (service == kAvTransportType) return avt(action, args);
    if (service == kRenderingControlType) return rcs(action, args);
    if (service == kConnectionManagerType) return cm(action, args);
    return fail(401);
}

RendererControl::Result RendererControl::avt(const std::string& action, const Args& args) {
    static const char* known[] = {"SetAVTransportURI", "GetMediaInfo", "GetTransportInfo", "GetPositionInfo", "GetDeviceCapabilities", "GetTransportSettings", "Stop",
                                  "Play", "Pause", "Seek", "Next", "Previous", "GetCurrentTransportActions"};
    bool found = false;
    for (const char* k : known) found = found || action == k;
    if (!found) return fail(401);
    int instance = 0;
    if (!has(args, "InstanceID") || !parseInt(get(args, "InstanceID"), instance)) return fail(402);
    if (instance != 0) return fail(718);

    if (action == "SetAVTransportURI") {
        if (!has(args, "CurrentURI")) return fail(402);
        int e = t_.setUri(get(args, "CurrentURI"), get(args, "CurrentURIMetaData"));
        return e == 0 ? ok() : fail(e);
    }
    if (action == "Play") {
        int e = t_.play(get(args, "Speed"));
        return e == 0 ? ok() : fail(e);
    }
    if (action == "Pause") {
        int e = t_.pause();
        return e == 0 ? ok() : fail(e);
    }
    if (action == "Stop") {
        int e = t_.stop();
        return e == 0 ? ok() : fail(e);
    }
    if (action == "Seek") return fail(t_.seek());
    if (action == "Next") return fail(t_.next());
    if (action == "Previous") return fail(t_.previous());

    AvtState s = t_.avtState();
    bool media = !s.uri.empty();
    if (action == "GetTransportInfo") return ok({{"CurrentTransportState", s.transportState}, {"CurrentTransportStatus", s.status}, {"CurrentSpeed", "1"}});
    if (action == "GetMediaInfo") {
        return ok({{"NrTracks", media ? "1" : "0"}, {"MediaDuration", s.durationText}, {"CurrentURI", s.uri}, {"CurrentURIMetaData", s.metadata}, {"NextURI", ""},
                   {"NextURIMetaData", ""}, {"PlayMedium", "NETWORK"}, {"RecordMedium", "NOT_IMPLEMENTED"}, {"WriteStatus", "NOT_IMPLEMENTED"}});
    }
    if (action == "GetPositionInfo") {
        std::string pos = formatUpnpTime(t_.state() == Transport::State::NoMedia ? 0 : b_.positionSeconds());
        return ok({{"Track", media ? "1" : "0"}, {"TrackDuration", s.durationText}, {"TrackMetaData", s.metadata}, {"TrackURI", s.uri}, {"RelTime", pos}, {"AbsTime", pos},
                   {"RelCount", "2147483647"}, {"AbsCount", "2147483647"}});
    }
    if (action == "GetDeviceCapabilities") return ok({{"PlayMedia", "NETWORK"}, {"RecMedia", "NOT_IMPLEMENTED"}, {"RecQualityModes", "NOT_IMPLEMENTED"}});
    if (action == "GetTransportSettings") return ok({{"PlayMode", "NORMAL"}, {"RecQualityMode", "NOT_IMPLEMENTED"}});
    return ok({{"Actions", s.actions}});  // GetCurrentTransportActions
}

RendererControl::Result RendererControl::rcs(const std::string& action, const Args& args) {
    static const char* known[] = {"ListPresets", "SelectPreset", "GetMute", "SetMute", "GetVolume", "SetVolume"};
    bool found = false;
    for (const char* k : known) found = found || action == k;
    if (!found) return fail(401);
    int instance = 0;
    if (!has(args, "InstanceID") || !parseInt(get(args, "InstanceID"), instance)) return fail(402);
    if (instance != 0) return fail(702);
    if (action == "ListPresets") return ok({{"CurrentPresetNameList", "FactoryDefaults"}});
    if (action == "SelectPreset") return get(args, "PresetName") == "FactoryDefaults" ? ok() : fail(701);
    if (get(args, "Channel") != "Master") return fail(402);  // one channel: the group
    if (action == "GetVolume") return ok({{"CurrentVolume", std::to_string(b_.volume())}});
    if (action == "GetMute") return ok({{"CurrentMute", b_.muted() ? "1" : "0"}});
    if (action == "SetVolume") {
        int v = 0;
        if (!parseInt(get(args, "DesiredVolume"), v)) return fail(402);
        if (v < 0 || v > 100) return fail(601);
        b_.setVolume(v);
        return ok();
    }
    bool m = false;  // SetMute
    if (!parseBool(get(args, "DesiredMute"), m)) return fail(402);
    b_.setMuted(m);
    return ok();
}

RendererControl::Result RendererControl::cm(const std::string& action, const Args& args) {
    if (action == "GetProtocolInfo") return ok({{"Source", ""}, {"Sink", sinkProtocolInfo()}});
    if (action == "GetCurrentConnectionIDs") return ok({{"ConnectionIDs", "0"}});
    if (action == "GetCurrentConnectionInfo") {
        int id = -1;
        if (!parseInt(get(args, "ConnectionID"), id)) return fail(402);
        if (id != 0) return fail(706);
        return ok({{"RcsID", "0"}, {"AVTransportID", "0"}, {"ProtocolInfo", ""}, {"PeerConnectionManager", ""}, {"PeerConnectionID", "-1"}, {"Direction", "Input"}, {"Status", "OK"}});
    }
    return fail(401);
}

}  // namespace mr
