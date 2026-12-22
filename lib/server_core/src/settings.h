// The settings of the server that the web UI edits: validated on every change, stored as one JSON text.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "buffer_plan.h"
#include "json.h"

namespace mr {

/// A player that the operator (or a controller, with the group manager role) added by its address, not found by mDNS. Its id is in Settings::players too.
struct ManualPlayer {
    std::string id;    // the host in lower case: the id of the player in the group
    std::string host;  // an IPv4 address or a name the device can resolve
    int port = 8928;
    std::string path = "/sendspin";
    std::string name;  // a name for it until it has told its own; may be empty
};

/// A station of internet radio that the operator saved: a name and the address of its stream.
struct Station {
    std::string name;  // 1 to 48 characters
    std::string url;   // an http:// or https:// address of at most 300 characters (what the input takes)
};

constexpr size_t kMaxStations = 20;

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
    int bufferMs = kBufferDefaultMs;  // 200 to 3000: the buffer at the players (see buffer_plan.h); applies after a restart
    bool visualizer = true;  // a display (visualizer role) gets the analysis of the audio; off: no analysis and no frames (the analysis takes a large part of a core). Applies from the next connection of a display
    bool flac = true;  // a player that takes FLAC gets FLAC (about half of the bytes of PCM for music); off: PCM for all. Applies from the next start of a stream
    bool autoplay = false;  // play the address again after a restart of the device (off: the device waits for a command)
    // the stations of internet radio that the operator saved (at most 20); the page plays one by setting the address and starting the input. They have their own keys in the flash
    // (the one string of the settings holds 4000 bytes at most), see state.cpp: {@code toJson(true, false)} is the form for that string
    std::vector<Station> stations;

    // the players of the group: the names they announce with mDNS (at most 8)
    std::vector<std::string> players;
    // the addresses of players that are added by hand (at most 8); an entry whose id is not in players is dropped
    std::vector<ManualPlayer> manualPlayers;
    // the output delay of a player that the operator chose (0 to 5000 ms), by the id of the player; a player that is not in it keeps its own value (at most 8)
    std::map<std::string, int> playerDelays;

    // the speaker of this device (a member of the group)
    bool localOutput = true;
    std::string output = "headphone";  // speaker, headphone, line
    int volume = 40;                   // 0 to 100
    bool muted = false;
    int outputDelayMs = 0;             // 0 to 5000

    /// Applies the members that {@code patch} has; every one is validated. Nothing changes if one is wrong. The password is only changed when {@code patch} names it.
    bool apply(const sp::Json& patch, std::string* error);

    /// @param secrets whether the web password is included (the stored form: yes; the form for the web UI: no, only whether there is one)
    /// @param withStations false: the stored form of the one string of the settings, whose stations are kept under keys of their own
    sp::Json toJson(bool secrets, bool withStations = true) const;

    static bool validOutput(const std::string& output);
};

/// Whether the input starts by itself now: the user switched autoplay on, there is an address, the device is on a network (not on its own setup network) and it has not started
/// since the restart (a stop by the user stays a stop).
bool shouldAutoplay(const Settings& settings, bool onNetwork, bool alreadyStarted);

}  // namespace mr
