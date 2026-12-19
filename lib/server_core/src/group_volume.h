// The volume of a group as a controller sees it, and how a new group volume is spread over the players (the algorithm of the Sendspin specification for the
// controller command "volume"): every player moves by the same amount; what a player can not take (above 100, below 0) goes to the others. Plain C++.
#pragma once
#include <vector>

namespace mr {

struct VolumeMember {
    int volume = 0;
    bool supportsVolume = true;
    bool muted = false;
    bool supportsMute = true;
};

/// The average volume of the members that have a volume, rounded to an integer; 100 if none has one.
int groupVolume(const std::vector<VolumeMember>& members);

/// True only if every member that can mute is muted; false if none can.
bool groupMuted(const std::vector<VolumeMember>& members);

/// The new volume of every member for a requested group volume (0 to 100): members without a volume keep theirs.
std::vector<int> applyGroupVolume(const std::vector<VolumeMember>& members, int requested);

}  // namespace mr
