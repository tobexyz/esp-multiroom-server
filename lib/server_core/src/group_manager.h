// The group manager role (_yaacc_group@v1) of the server: the state of the group that controllers are told, and what a command of a controller changes in the settings.
// The server runs one group of at most 8 players. No hardware here: the glue (group.cpp) reads the links and writes the settings.
#pragma once
#include <string>
#include <vector>

#include "group_role.h"
#include "settings.h"

namespace mr {

constexpr int kMaxGroupPlayers = 8;
/// The id of the speaker of the server itself in the group state (the DAC of the board). Removing it switches the speaker off, adding the address of the server itself switches it on.
constexpr const char* kLocalPlayerId = "local";

/// One player that the operator chose (in the settings), as its link reports it.
struct GroupPlayerView {
    std::string id;
    std::string name;   // as the player says it (empty: not known)
    std::string state;  // the state of the link: "ready", "streaming", "connecting", "handshaking", "waiting for the address", "waiting to connect again", "error", "not in the group"
    std::string error;  // why the last connection ended (empty: nothing)
    std::string address;  // the host the player was found at (an IP address), empty if not known: a controller that adds this address means this player
    bool selected = true;  // chosen in the settings; a player that is only known (found, not chosen) is not in the group state
};

/// The state for controllers. The players that are connected make the group (it does not exist while there is none), the others are pending. @param groupId the id the server
/// gives its group in group/update
sp::GroupManagerState groupManagerState(const std::string& groupId, const std::string& groupName, bool playing, const std::vector<GroupPlayerView>& players);

/// What a command that was offered does to the settings: add_player makes a manual player and chooses it, remove_player lets a player go. @param current the players now
/// (to tell whether the group exists). @return false (settings untouched) if the command has no effect: unknown player, already there, no room, a second group would be
/// needed
bool applyGroupCommand(const sp::GroupCommand& command, const std::string& groupId, const std::vector<GroupPlayerView>& current, Settings& settings);

}  // namespace mr
