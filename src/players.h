// The players of the group: found by mDNS (_sendspin._tcp), chosen in the settings, each with a link that streams to it.
#pragma once
#include <Arduino.h>

#include <string>
#include <vector>

#include "group_volume.h"
#include "player_link.h"

namespace players {

/// Starts the search task.
void begin();
/// The settings changed: links are made for the chosen players, and those that are not chosen any more are let go.
void applySettings();
/// Search now (the search also runs by itself every few seconds).
void rescan();

struct Entry {
    std::string id;
    std::string name;
    std::string address;  // "192.168.1.20:8928", empty if the player was not found yet
    bool found = false;
    bool selected = false;
    PlayerLink::Status link;
    bool hasLink = false;
    int delayMs = -1;  // the output delay that the operator chose for this player, -1: none
};
std::vector<Entry> list();

/// The volume or the mute of one player (not of the group). @return false if there is no such player in the group, it is not connected or does not take that command
bool setPlayerVolume(const std::string& id, int percent);
bool setPlayerMute(const std::string& id, bool muted);

/// The players of the group that are connected, with their volume and mute (for the group volume of a controller) and their links (to send the new values).
void connectedMembers(std::vector<mr::VolumeMember>& members, std::vector<PlayerLink*>& links);

}  // namespace players
