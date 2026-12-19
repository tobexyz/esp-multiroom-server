// DIDL-Lite, the metadata that a control point sends with the address of a track (title, artist, resource), and the time format of UPnP.
#pragma once
#include <string>

namespace mr {

struct DidlInfo {
    std::string title;
    std::string creator;  // dc:creator, else upnp:artist
    std::string upnpClass;
    std::string mime;           // from the protocolInfo of the resource ("audio/flac")
    int durationSeconds = -1;   // the duration of the resource, -1 if there is none
};

/// @return false if the text is not DIDL-Lite (empty, "NOT_IMPLEMENTED", no item)
bool parseDidl(const std::string& didl, DidlInfo& out);

/// "H:MM:SS" with an optional fraction to whole seconds; -1 if it is not a time.
int parseUpnpTime(const std::string& text);
/// "H:MM:SS".
std::string formatUpnpTime(int seconds);

}  // namespace mr
