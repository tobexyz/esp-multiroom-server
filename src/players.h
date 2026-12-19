// The players of the group: found by mDNS (_sendspin._tcp), chosen in the settings, each with a link that streams to it.
#pragma once
#include <Arduino.h>

#include <string>
#include <vector>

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
};
std::vector<Entry> list();

}  // namespace players
