#include "group.h"

#include "event_log.h"
#include "group_volume.h"
#include "input_task.h"
#include "players.h"
#include "state.h"
#include "stream.h"

namespace group {

sp::ControllerState controllerState() {
    std::vector<mr::VolumeMember> members;
    std::vector<PlayerLink*> links;
    players::connectedMembers(members, links);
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
        players::connectedMembers(members, links);
        std::vector<int> volumes = mr::applyGroupVolume(members, c.volume);
        for (size_t i = 0; i < links.size(); i++) {
            if (members[i].supportsVolume) links[i]->requestVolume(volumes[i]);
        }
    } else if (c.command == "mute") {
        std::vector<mr::VolumeMember> members;
        std::vector<PlayerLink*> links;
        players::connectedMembers(members, links);
        for (size_t i = 0; i < links.size(); i++) {
            if (members[i].supportsMute) links[i]->requestMute(c.mute == 1);
        }
    }
}

}  // namespace group
