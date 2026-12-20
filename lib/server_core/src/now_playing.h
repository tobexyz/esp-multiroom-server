// What the server tells its clients about the track that plays (the metadata role): the title of a stream as the station sent it, split into artist and title.
#pragma once
#include <string>

#include "server_session.h"

namespace mr {

struct NowPlaying {
    std::string title;
    std::string artist;
};

/// Stations send "Artist - Title". Splits at the first " - " (or " – ") when both sides have text; anything else is the title. Surrounding spaces are cut.
NowPlaying splitStreamTitle(const std::string& text);

/// What the input knows about what plays.
struct NowPlayingInput {
    std::string state;         // the input's state: idle, connecting, playing, reconnecting, ended, error
    bool paused = false;       // a control point paused the track
    std::string title;
    bool streamTitle = false;  // the title is the one the station sends ("Artist - Title"), not the name that a control point gave
    std::string station;       // the name of the station (icy-name)
    int positionSeconds = 0;
};

/// The metadata that clients with the metadata role are told: the title (the station's one split into artist and title), the station as the album, and while something plays
/// or is paused the position (no duration: a stream has none, a track of a control point is not measured). Nothing when nothing plays.
sp::TrackMetadata trackMetadata(const NowPlayingInput& in);

}  // namespace mr
