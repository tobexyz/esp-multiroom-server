// The group as a controller sees it: its state (what can be done, the volume and the mute of the players together) and what the commands of a controller do.
#pragma once
#include <string>

#include "group_role.h"
#include "server_session.h"

namespace group {

/// What controller clients are told: the commands (play, pause, stop, volume, mute: the input is a stream, so no next, previous or seek), the group volume and mute.
sp::ControllerState controllerState();
/// What the clients with the metadata role are told: the title (artist and title of a station, the name a control point gave), the station, the position.
sp::TrackMetadata trackMetadata();
/// A stream is running.
bool playing();
/// A command of a controller client.
void handleCommand(const sp::ControllerCommand& command);

/// What clients with the group manager role are told: the players of the group and those that are not connected yet (see group_manager.h).
sp::GroupManagerState managerState(const std::string& groupId);
/// A command of such a client that was offered and is well formed: adds a player by its address or lets one go.
void handleGroupCommand(const sp::GroupCommand& command, const std::string& groupId);

}  // namespace group
