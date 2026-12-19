// What a MediaRenderer:1 says about itself: the device description, the descriptions of its three services (AVTransport, RenderingControl, ConnectionManager), the
// documents of the events (LastChange) and the protocols it takes. Text only: no sockets.
#pragma once
#include <string>

#include "soap.h"

namespace mr {

constexpr const char* kDeviceType = "urn:schemas-upnp-org:device:MediaRenderer:1";
constexpr const char* kAvTransportType = "urn:schemas-upnp-org:service:AVTransport:1";
constexpr const char* kRenderingControlType = "urn:schemas-upnp-org:service:RenderingControl:1";
constexpr const char* kConnectionManagerType = "urn:schemas-upnp-org:service:ConnectionManager:1";

/// @param udn "uuid:...."
std::string deviceDescription(const std::string& friendlyName, const std::string& udn, const std::string& version);

/// The service description (SCPD) of "AVTransport", "RenderingControl" or "ConnectionManager".
bool scpdExists(const std::string& service);
std::string scpd(const std::string& service);

/// What the LastChange of AVTransport tells.
struct AvtState {
    std::string transportState = "NO_MEDIA_PRESENT";  // STOPPED, PLAYING, PAUSED_PLAYBACK, TRANSITIONING, NO_MEDIA_PRESENT
    std::string status = "OK";                        // OK, ERROR_OCCURRED
    std::string uri;
    std::string metadata;
    std::string durationText = "0:00:00";
    std::string actions;  // "Play,Stop"
    std::string playMode = "NORMAL";
};
std::string avtLastChange(const AvtState& state);
std::string rcsLastChange(int volume, bool mute);
/// The body of a NOTIFY: <e:propertyset> with one property per pair (the values are escaped).
std::string propertySet(const SoapArgs& properties);

/// The protocolInfo list of what the renderer plays ("http-get:*:audio/mpeg:*,...").
std::string sinkProtocolInfo();

}  // namespace mr
