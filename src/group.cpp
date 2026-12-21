#include "group.h"

#include <WiFi.h>

#include "event_log.h"
#include "group_manager.h"
#include "group_volume.h"
#include "input_task.h"
#include "local_output.h"
#include "now_playing.h"
#include "players.h"
#include "state.h"
#include "stream.h"

namespace group {

namespace {

/// The members of the group for the volume: the connected players, then the speaker of this device.
bool gather(std::vector<mr::VolumeMember>& members, std::vector<PlayerLink*>& links) {
    players::connectedMembers(members, links);
    mr::VolumeMember local;
    if (!local_output::volumeMember(local)) return false;
    members.push_back(local);
    return true;
}

void setLocal(const char* key, const sp::Json& value) {
    sp::Json patch = sp::Json::object();
    patch.set(key, value);
    std::string err;
    state::changeSettings(patch, &err);
}

/// The players the operator chose, as their links report them.
std::vector<mr::GroupPlayerView> playerViews() {
    std::vector<mr::GroupPlayerView> views;
    {
        // the speaker of this device is a player of the group like the others (first, so that it always has its place among the 8)
        mr::Settings settings = state::settings();
        mr::GroupPlayerView local;
        local.id = mr::kLocalPlayerId;
        local.name = settings.deviceName + " (this device)";
        local.address = WiFi.localIP().toString().c_str();
        local.selected = settings.localOutput;
        if (!settings.localOutput) {
            local.state = "not in the group";
        } else if (local_output::enabled()) {
            local.state = stream::running() ? "streaming" : "ready";
        } else {
            local.state = "error";
            local.error = "the DAC is not ready";
        }
        views.push_back(local);
    }
    for (const players::Entry& e : players::list()) {
        if (!e.selected && !e.found) continue;
        mr::GroupPlayerView v;
        v.id = e.id;
        v.selected = e.selected;
        v.address = e.address.substr(0, e.address.rfind(':'));  // "192.168.1.20:8928": the host
        if (!e.selected) {
            v.name = e.name == e.id ? "" : e.name;
            v.state = "not in the group";  // known, not in the group: only a controller that names its address picks it
            views.push_back(v);
            continue;
        }
        if (e.hasLink) {
            v.name = e.link.name;
            v.state = e.link.state;
            v.error = e.link.error;
        } else {
            // chosen, but there is no link: the server makes at most 8 links until it restarts
            v.name = e.name == e.id ? "" : e.name;
            v.state = "error";
            v.error = "not connected: the same device as another entry, or no free link left until the server restarts";
        }
        views.push_back(v);
    }
    return views;
}

}  // namespace

sp::ControllerState controllerState() {
    std::vector<mr::VolumeMember> members;
    std::vector<PlayerLink*> links;
    gather(members, links);
    sp::ControllerState s;
    s.commands = {"play", "pause", "stop"};
    bool volume = false, mute = false;
    for (const mr::VolumeMember& m : members) {
        volume = volume || m.supportsVolume;
        mute = mute || m.supportsMute;
    }
    // a group in which nobody has a volume (or a mute) does not offer the command
    if (volume) s.commands.push_back("volume");
    if (mute) s.commands.push_back("mute");
    s.volume = mr::groupVolume(members);
    s.muted = mr::groupMuted(members);
    return s;
}

sp::TrackMetadata trackMetadata() {
    input_task::Status st = input_task::status();
    mr::NowPlayingInput in;
    in.state = st.state;
    in.paused = st.paused;
    in.title = st.title;
    in.streamTitle = st.streamTitle;
    in.station = st.station;
    in.positionSeconds = input_task::positionSeconds();
    return mr::trackMetadata(in);
}

bool playing() { return stream::running(); }

void handleCommand(const sp::ControllerCommand& c) {
    event_log::add("controller: %s", c.command.c_str());
    if (c.command == "play") {
        if (!input_task::active() && !state::settings().inputUrl.empty()) input_task::play();
    } else if (c.command == "pause" || c.command == "stop") {
        input_task::stop();  // a live stream has no position to keep: pause is a stop
    } else if (c.command == "volume") {
        std::vector<mr::VolumeMember> members;
        std::vector<PlayerLink*> links;
        bool local = gather(members, links);
        std::vector<int> volumes = mr::applyGroupVolume(members, c.volume);
        for (size_t i = 0; i < links.size(); i++) {
            if (members[i].supportsVolume) links[i]->requestVolume(volumes[i]);
        }
        if (local) setLocal("volume", sp::Json::integer(volumes.back()));
    } else if (c.command == "mute") {
        std::vector<mr::VolumeMember> members;
        std::vector<PlayerLink*> links;
        bool local = gather(members, links);
        for (size_t i = 0; i < links.size(); i++) {
            if (members[i].supportsMute) links[i]->requestMute(c.mute == 1);
        }
        if (local) setLocal("muted", sp::Json::boolean(c.mute == 1));
    }
}

sp::GroupManagerState managerState(const std::string& groupId) {
    return mr::groupManagerState(groupId, state::settings().deviceName, playing(), playerViews());
}

void handleGroupCommand(const sp::GroupCommand& c, const std::string& groupId) {
    mr::Settings next = state::settings();
    if (!mr::applyGroupCommand(c, groupId, playerViews(), next)) {
        event_log::add("controller: group command without effect");
        return;
    }
    // only what the command can change goes into the patch
    sp::Json full = next.toJson(true);
    sp::Json patch = sp::Json::object();
    patch.set("localOutput", *full.get("localOutput"));
    patch.set("players", *full.get("players"));
    patch.set("manualPlayers", *full.get("manualPlayers"));
    patch.set("playerDelays", *full.get("playerDelays"));
    std::string err;
    if (!state::changeSettings(patch, &err)) {
        event_log::add("controller: group command refused (%s)", err.c_str());
        return;
    }
    event_log::add("controller: %s %s", c.kind == sp::GroupCommand::Kind::AddPlayer ? "added player" : "removed player",
                   c.kind == sp::GroupCommand::Kind::AddPlayer ? c.host.c_str() : c.playerId.c_str());
    local_output::applySettings();  // the speaker of this device may have been switched on or off
    players::applySettings();
}

}  // namespace group
