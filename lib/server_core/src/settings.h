// The settings of the server that the web UI edits: validated on every change, stored as one JSON text.
#pragma once
#include <string>
#include <vector>

#include "json.h"

namespace mr {

struct Settings {
    // the device
    std::string deviceName = "ESP Multiroom Server";
    std::string webPassword;  // empty: the web UI is open (the user name is "admin")

    // the Sendspin controllers (YAACC, Music Assistant style clients) may connect and control play, stop and the volume
    bool controller = true;

    // the DLNA/UPnP renderer: control points (YAACC, BubbleUPnP, ...) can play an address on the group. UPnP has no authentication, hence a switch
    bool dlna = true;

    // the input
    bool httpsInsecure = false;  // https: do not check the certificate of the server (self-signed, a root the device does not know)
    std::string inputUrl;  // an http:// address; empty: no input

    // the players of the group: the names they announce with mDNS (at most 8)
    std::vector<std::string> players;

    // the speaker of this device (a member of the group)
    bool localOutput = true;
    std::string output = "headphone";  // speaker, headphone, line
    int volume = 40;                   // 0 to 100
    bool muted = false;
    int outputDelayMs = 0;             // 0 to 5000

    /// Applies the members that {@code patch} has; every one is validated. Nothing changes if one is wrong. The password is only changed when {@code patch} names it.
    bool apply(const sp::Json& patch, std::string* error);

    /// @param secrets whether the web password is included (the stored form: yes; the form for the web UI: no, only whether there is one)
    sp::Json toJson(bool secrets) const;

    static bool validOutput(const std::string& output);
};

}  // namespace mr
