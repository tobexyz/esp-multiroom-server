#include "group.h"

#include "event_log.h"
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

}  // namespace group
