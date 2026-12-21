#include "group_manager.h"

#include <algorithm>

namespace mr {

namespace {

bool connected(const GroupPlayerView& p) { return p.state == "ready" || p.state == "streaming"; }

/// A text cut at {@code max} bytes, not inside a UTF-8 sequence.
std::string cut(const std::string& s, size_t max) {
    if (s.size() <= max) return s;
    size_t n = max;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    return s.substr(0, n);
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

}  // namespace

sp::GroupManagerState groupManagerState(const std::string& groupId, const std::string& groupName, bool playing, const std::vector<GroupPlayerView>& players) {
    sp::GroupManagerState s;
    s.maxGroups = 1;
    s.maxPlayers = kMaxGroupPlayers;
    sp::GroupEntry group;
    group.groupId = groupId;
    group.groupName = cut(groupName, 64);
    group.playing = playing;
    std::vector<std::string> seen;
    size_t counted = 0;
    for (const GroupPlayerView& p : players) {
        if (!p.selected || p.state == "not in the group" || counted >= (size_t)kMaxGroupPlayers) continue;
        if (std::find(seen.begin(), seen.end(), p.id) != seen.end()) continue;
        seen.push_back(p.id);
        counted++;
        if (connected(p)) {
            sp::GroupPlayer g;
            g.playerId = cut(p.id, 64);
            g.name = cut(p.name.empty() ? p.id : p.name, 64);
            g.removable = true;  // this server dials every player it has: ending the connection and not dialling again is what remove_player does
            group.players.push_back(g);
            continue;
        }
        sp::PendingPlayer q;
        q.playerId = cut(p.id, 64);
        q.name = cut(p.name, 64);
        // "error" is the state in which the link gave up; an unreachable player is told too, while the next try is still to come
        q.error = p.state == "error" || (p.state == "waiting to connect again" && !p.error.empty());
        if (q.error) q.errorText = cut(p.error.empty() ? "connection failed" : p.error, 255);
        s.pending.push_back(q);
    }
    if (!group.players.empty()) s.groups.push_back(group);
    if (counted < (size_t)kMaxGroupPlayers) s.supportedCommands.push_back("add_player");
    if (counted > 0) s.supportedCommands.push_back("remove_player");
    return s;
}

bool applyGroupCommand(const sp::GroupCommand& c, const std::string& groupId, const std::vector<GroupPlayerView>& current, Settings& settings) {
    auto chosen = [&](const std::string& id) { return std::find(settings.players.begin(), settings.players.end(), id) != settings.players.end(); };
    // the speaker of the server counts for the room like a player
    int taken = (int)settings.players.size() + (settings.localOutput ? 1 : 0);
    if (c.kind == sp::GroupCommand::Kind::AddPlayer) {
        std::string id = lower(c.host);
        if (id.empty() || id.size() > 63 || chosen(id) || taken >= kMaxGroupPlayers) return false;
        // a player that is connected makes a group; with one running, the player has to join it (a second group is more than the server runs)
        bool groupExists = false;
        for (const GroupPlayerView& p : current) groupExists = groupExists || connected(p);
        if (groupExists && !(c.hasGroupId && c.groupId == groupId)) return false;
        // a device that the search found is one player: the controller names it by its address, the server knows it by its own id. A second entry for the same address would
        // be a second connection to the same device, and a device takes one server at a time.
        for (const GroupPlayerView& p : current) {
            if (p.address.empty() || lower(p.address) != id) continue;
            if (p.selected || chosen(p.id)) return false;  // it is in the group already
            if (p.id == kLocalPlayerId) {
                settings.localOutput = true;  // the address of the server itself: its own speaker, not a connection to itself
                return true;
            }
            settings.players.push_back(p.id);
            return true;
        }
        ManualPlayer m;
        m.id = id;
        m.host = c.host;
        m.port = c.port;
        m.path = c.effectivePath();
        m.name = c.name;
        settings.players.push_back(id);
        settings.manualPlayers.push_back(m);
        return true;
    }
    if (c.kind == sp::GroupCommand::Kind::RemovePlayer) {
        if (c.playerId == kLocalPlayerId) {
            if (!settings.localOutput) return false;
            settings.localOutput = false;
            return true;
        }
        if (!chosen(c.playerId)) return false;
        settings.players.erase(std::remove(settings.players.begin(), settings.players.end(), c.playerId), settings.players.end());
        for (size_t i = 0; i < settings.manualPlayers.size();) {
            if (settings.manualPlayers[i].id == c.playerId) settings.manualPlayers.erase(settings.manualPlayers.begin() + (long)i);
            else i++;
        }
        settings.playerDelays.erase(c.playerId);
        return true;
    }
    return false;  // move_player and rename_group are not offered
}

}  // namespace mr
