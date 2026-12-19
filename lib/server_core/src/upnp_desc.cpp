#include "upnp_desc.h"

#include "xml_text.h"

namespace mr {

namespace {

struct Arg {
    const char* name;
    bool in;
    const char* var;
};
struct Action {
    const char* name;
    std::vector<Arg> args;
};
struct Var {
    const char* name;
    const char* type;
    bool events;
    std::vector<const char*> allowed;
    const char* range;  // "min,max,step" or null
};
struct Service {
    const char* name;
    std::vector<Action> actions;
    std::vector<Var> vars;
};

const Arg kInstance = {"InstanceID", true, "A_ARG_TYPE_InstanceID"};

const std::vector<Service>& services() {
    static const std::vector<Service> all = {
        {"AVTransport",
         {{"SetAVTransportURI", {kInstance, {"CurrentURI", true, "AVTransportURI"}, {"CurrentURIMetaData", true, "AVTransportURIMetaData"}}},
          {"GetMediaInfo",
           {kInstance,
            {"NrTracks", false, "NumberOfTracks"},
            {"MediaDuration", false, "CurrentMediaDuration"},
            {"CurrentURI", false, "AVTransportURI"},
            {"CurrentURIMetaData", false, "AVTransportURIMetaData"},
            {"NextURI", false, "NextAVTransportURI"},
            {"NextURIMetaData", false, "NextAVTransportURIMetaData"},
            {"PlayMedium", false, "PlaybackStorageMedium"},
            {"RecordMedium", false, "RecordStorageMedium"},
            {"WriteStatus", false, "RecordMediumWriteStatus"}}},
          {"GetTransportInfo",
           {kInstance, {"CurrentTransportState", false, "TransportState"}, {"CurrentTransportStatus", false, "TransportStatus"}, {"CurrentSpeed", false, "TransportPlaySpeed"}}},
          {"GetPositionInfo",
           {kInstance,
            {"Track", false, "CurrentTrack"},
            {"TrackDuration", false, "CurrentTrackDuration"},
            {"TrackMetaData", false, "CurrentTrackMetaData"},
            {"TrackURI", false, "CurrentTrackURI"},
            {"RelTime", false, "RelativeTimePosition"},
            {"AbsTime", false, "AbsoluteTimePosition"},
            {"RelCount", false, "RelativeCounterPosition"},
            {"AbsCount", false, "AbsoluteCounterPosition"}}},
          {"GetDeviceCapabilities",
           {kInstance, {"PlayMedia", false, "PossiblePlaybackStorageMedia"}, {"RecMedia", false, "PossibleRecordStorageMedia"}, {"RecQualityModes", false, "PossibleRecordQualityModes"}}},
          {"GetTransportSettings", {kInstance, {"PlayMode", false, "CurrentPlayMode"}, {"RecQualityMode", false, "CurrentRecordQualityMode"}}},
          {"Stop", {kInstance}},
          {"Play", {kInstance, {"Speed", true, "TransportPlaySpeed"}}},
          {"Pause", {kInstance}},
          {"Seek", {kInstance, {"Unit", true, "A_ARG_TYPE_SeekMode"}, {"Target", true, "A_ARG_TYPE_SeekTarget"}}},
          {"Next", {kInstance}},
          {"Previous", {kInstance}},
          {"GetCurrentTransportActions", {kInstance, {"Actions", false, "CurrentTransportActions"}}}},
         {{"TransportState", "string", false, {"STOPPED", "PAUSED_PLAYBACK", "PLAYING", "TRANSITIONING", "NO_MEDIA_PRESENT"}, nullptr},
          {"TransportStatus", "string", false, {"OK", "ERROR_OCCURRED"}, nullptr},
          {"PlaybackStorageMedium", "string", false, {}, nullptr},
          {"RecordStorageMedium", "string", false, {}, nullptr},
          {"PossiblePlaybackStorageMedia", "string", false, {}, nullptr},
          {"PossibleRecordStorageMedia", "string", false, {}, nullptr},
          {"CurrentPlayMode", "string", false, {"NORMAL"}, nullptr},
          {"TransportPlaySpeed", "string", false, {"1"}, nullptr},
          {"RecordMediumWriteStatus", "string", false, {}, nullptr},
          {"CurrentRecordQualityMode", "string", false, {}, nullptr},
          {"PossibleRecordQualityModes", "string", false, {}, nullptr},
          {"NumberOfTracks", "ui4", false, {}, "0,1,1"},
          {"CurrentTrack", "ui4", false, {}, "0,1,1"},
          {"CurrentTrackDuration", "string", false, {}, nullptr},
          {"CurrentMediaDuration", "string", false, {}, nullptr},
          {"CurrentTrackMetaData", "string", false, {}, nullptr},
          {"CurrentTrackURI", "string", false, {}, nullptr},
          {"AVTransportURI", "string", false, {}, nullptr},
          {"AVTransportURIMetaData", "string", false, {}, nullptr},
          {"NextAVTransportURI", "string", false, {}, nullptr},
          {"NextAVTransportURIMetaData", "string", false, {}, nullptr},
          {"RelativeTimePosition", "string", false, {}, nullptr},
          {"AbsoluteTimePosition", "string", false, {}, nullptr},
          {"RelativeCounterPosition", "i4", false, {}, nullptr},
          {"AbsoluteCounterPosition", "i4", false, {}, nullptr}  /* the specification says ui4, but Cling (YAACC) casts both counters to Integer */,
          {"CurrentTransportActions", "string", false, {}, nullptr},
          {"LastChange", "string", true, {}, nullptr},
          {"A_ARG_TYPE_SeekMode", "string", false, {"REL_TIME", "TRACK_NR"}, nullptr},
          {"A_ARG_TYPE_SeekTarget", "string", false, {}, nullptr},
          {"A_ARG_TYPE_InstanceID", "ui4", false, {}, nullptr}}},
        {"RenderingControl",
         {{"ListPresets", {kInstance, {"CurrentPresetNameList", false, "PresetNameList"}}},
          {"SelectPreset", {kInstance, {"PresetName", true, "A_ARG_TYPE_PresetName"}}},
          {"GetMute", {kInstance, {"Channel", true, "A_ARG_TYPE_Channel"}, {"CurrentMute", false, "Mute"}}},
          {"SetMute", {kInstance, {"Channel", true, "A_ARG_TYPE_Channel"}, {"DesiredMute", true, "Mute"}}},
          {"GetVolume", {kInstance, {"Channel", true, "A_ARG_TYPE_Channel"}, {"CurrentVolume", false, "Volume"}}},
          {"SetVolume", {kInstance, {"Channel", true, "A_ARG_TYPE_Channel"}, {"DesiredVolume", true, "Volume"}}}},
         {{"PresetNameList", "string", false, {}, nullptr},
          {"LastChange", "string", true, {}, nullptr},
          {"Mute", "boolean", false, {}, nullptr},
          {"Volume", "ui2", false, {}, "0,100,1"},
          {"A_ARG_TYPE_Channel", "string", false, {"Master"}, nullptr},
          {"A_ARG_TYPE_InstanceID", "ui4", false, {}, nullptr},
          {"A_ARG_TYPE_PresetName", "string", false, {"FactoryDefaults"}, nullptr}}},
        {"ConnectionManager",
         {{"GetProtocolInfo", {{"Source", false, "SourceProtocolInfo"}, {"Sink", false, "SinkProtocolInfo"}}},
          {"GetCurrentConnectionIDs", {{"ConnectionIDs", false, "CurrentConnectionIDs"}}},
          {"GetCurrentConnectionInfo",
           {{"ConnectionID", true, "A_ARG_TYPE_ConnectionID"},
            {"RcsID", false, "A_ARG_TYPE_RcsID"},
            {"AVTransportID", false, "A_ARG_TYPE_AVTransportID"},
            {"ProtocolInfo", false, "A_ARG_TYPE_ProtocolInfo"},
            {"PeerConnectionManager", false, "A_ARG_TYPE_ConnectionManager"},
            {"PeerConnectionID", false, "A_ARG_TYPE_ConnectionID"},
            {"Direction", false, "A_ARG_TYPE_Direction"},
            {"Status", false, "A_ARG_TYPE_ConnectionStatus"}}}},
         {{"SourceProtocolInfo", "string", true, {}, nullptr},
          {"SinkProtocolInfo", "string", true, {}, nullptr},
          {"CurrentConnectionIDs", "string", true, {}, nullptr},
          {"A_ARG_TYPE_ConnectionStatus", "string", false, {"OK", "ContentFormatMismatch", "InsufficientBandwidth", "UnreliableChannel", "Unknown"}, nullptr},
          {"A_ARG_TYPE_ConnectionManager", "string", false, {}, nullptr},
          {"A_ARG_TYPE_Direction", "string", false, {"Input", "Output"}, nullptr},
          {"A_ARG_TYPE_ProtocolInfo", "string", false, {}, nullptr},
          {"A_ARG_TYPE_ConnectionID", "i4", false, {}, nullptr},
          {"A_ARG_TYPE_AVTransportID", "i4", false, {}, nullptr},
          {"A_ARG_TYPE_RcsID", "i4", false, {}, nullptr}}}};
    return all;
}

std::string tag(const char* name, const std::string& text) { return std::string("<") + name + ">" + text + "</" + name + ">"; }

std::string serviceEntry(const char* name) {
    std::string n = name;
    return "<service><serviceType>urn:schemas-upnp-org:service:" + n + ":1</serviceType><serviceId>urn:upnp-org:serviceId:" + n + "</serviceId><SCPDURL>/upnp/" + n +
           ".xml</SCPDURL><controlURL>/upnp/" + n + "/control</controlURL><eventSubURL>/upnp/" + n + "/event</eventSubURL></service>";
}

std::string val(const char* name, const std::string& v) { return std::string("<") + name + " val=\"" + xml::escape(v) + "\"/>"; }
}  // namespace

std::string deviceDescription(const std::string& friendlyName, const std::string& udn, const std::string& version) {
    std::string d = "<?xml version=\"1.0\"?>\r\n<root xmlns=\"urn:schemas-upnp-org:device-1-0\" xmlns:dlna=\"urn:schemas-dlna-org:device-1-0\">";
    d += "<specVersion><major>1</major><minor>0</minor></specVersion><device>";
    d += "<dlna:X_DLNADOC>DMR-1.50</dlna:X_DLNADOC>";
    d += tag("deviceType", kDeviceType);
    d += tag("friendlyName", xml::escape(friendlyName));
    d += tag("manufacturer", "esp-multiroom-server");
    d += tag("manufacturerURL", "https://github.com/tobexyz/esp-multiroom-server");
    d += tag("modelDescription", "Sendspin multiroom server with a DLNA renderer");
    d += tag("modelName", "esp-multiroom-server");
    d += tag("modelNumber", xml::escape(version));
    d += tag("UDN", xml::escape(udn));
    d += "<serviceList>" + serviceEntry("AVTransport") + serviceEntry("RenderingControl") + serviceEntry("ConnectionManager") + "</serviceList>";
    d += "</device></root>";
    return d;
}

bool scpdExists(const std::string& service) {
    for (const Service& s : services()) {
        if (service == s.name) return true;
    }
    return false;
}

std::string scpd(const std::string& service) {
    for (const Service& s : services()) {
        if (service != s.name) continue;
        std::string x = "<?xml version=\"1.0\"?>\r\n<scpd xmlns=\"urn:schemas-upnp-org:service-1-0\"><specVersion><major>1</major><minor>0</minor></specVersion><actionList>";
        for (const Action& a : s.actions) {
            x += "<action><name>" + std::string(a.name) + "</name>";
            if (!a.args.empty()) {
                x += "<argumentList>";
                for (const Arg& g : a.args) {
                    x += "<argument><name>" + std::string(g.name) + "</name><direction>" + (g.in ? "in" : "out") + "</direction><relatedStateVariable>" + g.var +
                         "</relatedStateVariable></argument>";
                }
                x += "</argumentList>";
            }
            x += "</action>";
        }
        x += "</actionList><serviceStateTable>";
        for (const Var& v : s.vars) {
            x += std::string("<stateVariable sendEvents=\"") + (v.events ? "yes" : "no") + "\"><name>" + v.name + "</name><dataType>" + v.type + "</dataType>";
            if (!v.allowed.empty()) {
                x += "<allowedValueList>";
                for (const char* a : v.allowed) x += std::string("<allowedValue>") + a + "</allowedValue>";
                x += "</allowedValueList>";
            }
            if (v.range != nullptr) {
                int lo = 0, hi = 0, step = 1;
                sscanf(v.range, "%d,%d,%d", &lo, &hi, &step);
                x += "<allowedValueRange><minimum>" + std::to_string(lo) + "</minimum><maximum>" + std::to_string(hi) + "</maximum><step>" + std::to_string(step) + "</step></allowedValueRange>";
            }
            x += "</stateVariable>";
        }
        x += "</serviceStateTable></scpd>";
        return x;
    }
    return std::string();
}

std::string avtLastChange(const AvtState& s) {
    std::string x = "<Event xmlns=\"urn:schemas-upnp-org:metadata-1-0/AVT/\"><InstanceID val=\"0\">";
    x += val("TransportState", s.transportState);
    x += val("TransportStatus", s.status);
    x += val("CurrentPlayMode", s.playMode);
    x += val("TransportPlaySpeed", "1");
    x += val("NumberOfTracks", s.uri.empty() ? "0" : "1");
    x += val("CurrentTrack", s.uri.empty() ? "0" : "1");
    x += val("CurrentTrackDuration", s.durationText);
    x += val("CurrentMediaDuration", s.durationText);
    x += val("CurrentTrackURI", s.uri);
    x += val("CurrentTrackMetaData", s.metadata);
    x += val("AVTransportURI", s.uri);
    x += val("AVTransportURIMetaData", s.metadata);
    x += val("CurrentTransportActions", s.actions);
    x += "</InstanceID></Event>";
    return x;
}

std::string rcsLastChange(int volume, bool mute) {
    return "<Event xmlns=\"urn:schemas-upnp-org:metadata-1-0/RCS/\"><InstanceID val=\"0\"><Volume channel=\"Master\" val=\"" + std::to_string(volume) +
           "\"/><Mute channel=\"Master\" val=\"" + (mute ? "1" : "0") + "\"/></InstanceID></Event>";
}

std::string propertySet(const SoapArgs& properties) {
    std::string x = "<?xml version=\"1.0\"?>\r\n<e:propertyset xmlns:e=\"urn:schemas-upnp-org:event-1-0\">";
    for (const auto& p : properties) x += "<e:property><" + p.first + ">" + xml::escape(p.second) + "</" + p.first + "></e:property>";
    x += "</e:propertyset>";
    return x;
}

std::string sinkProtocolInfo() {
    return "http-get:*:audio/mpeg:*,http-get:*:audio/flac:*,http-get:*:audio/x-flac:*,http-get:*:audio/wav:*,http-get:*:audio/x-wav:*,"
           "http-get:*:audio/L16;rate=44100;channels=2:*,http-get:*:audio/L16;rate=48000;channels=2:*";
}

}  // namespace mr
