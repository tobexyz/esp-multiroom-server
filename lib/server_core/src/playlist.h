// Playlists of internet radio: an M3U file (one address per line, # for comments) or a PLS file ([playlist] with File1=, File2=...) that names the address of the
// stream. HLS (an M3U with #EXT-X- tags that lists segments) is told apart: it is not played. Plain C++.
#pragma once
#include <string>
#include <vector>

namespace mr {

struct PlaylistResult {
    std::vector<std::string> urls;  // in the order of the playlist, at most 32, each at most 300 bytes
    bool hls = false;               // a segmented HLS stream, not a playlist of streams
};

PlaylistResult parsePlaylist(const std::string& text);

}  // namespace mr
