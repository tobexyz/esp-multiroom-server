// The group as a controller sees it: its state (what can be done, the volume and the mute of the players together) and what the commands of a controller do.
#pragma once
#include "server_session.h"

namespace group {

/// What controller clients are told: the commands (play, pause, stop, volume, mute: the input is a stream, so no next, previous or seek), the group volume and mute.
sp::ControllerState controllerState();
/// A stream is running.
bool playing();
/// A command of a controller client.
void handleCommand(const sp::ControllerCommand& command);

}  // namespace group
