// The group manager role on the server: what the state of the group says (the players that are connected are in the group, the others are pending) and what a command
// changes in the settings. The server runs one group (max_groups 1) and at most 8 players.
#include "check.h"
#include "group_manager.h"

using mr::GroupPlayerView;
using sp::GroupCommand;

namespace {
const char* kGroup = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8";

GroupPlayerView view(const char* id, const char* state, const char* error = "", const char* name = "") {
    GroupPlayerView v;
    v.id = id;
    v.name = name;
    v.state = state;
    v.error = error;
    return v;
}

GroupCommand addCmd(const char* host, int port = 8928, bool withGroup = false) {
    GroupCommand c;
    c.kind = GroupCommand::Kind::AddPlayer;
    c.host = host;
    c.port = port;
    c.hasGroupId = withGroup;
    if (withGroup) c.groupId = kGroup;
    return c;
}

GroupCommand removeCmd(const char* id) {
    GroupCommand c;
    c.kind = GroupCommand::Kind::RemovePlayer;
    c.playerId = id;
    return c;
}
}  // namespace

// ------------------------------------------------------------------ the state

TEST(group_manager_with_no_players_the_group_does_not_exist_and_only_add_is_offered) {
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, {});
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK(s.groups.empty());
    CHECK(s.pending.empty());
    CHECK_EQ(s.maxGroups, 1);
    CHECK_EQ(s.maxPlayers, 8);
    CHECK(s.supportedCommands == std::vector<std::string>({"add_player"}));
}

TEST(group_manager_connected_players_are_the_group_and_the_others_are_pending) {
    std::vector<GroupPlayerView> v = {view("kitchen", "streaming", "", "Kitchen speaker"), view("hall", "ready"), view("garage", "connecting"),
                                      view("attic", "waiting for the address"), view("cellar", "handshaking")};
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", true, v);
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK_EQ(s.groups.size(), (size_t)1);
    CHECK_STR(s.groups[0].groupId, kGroup);
    CHECK_STR(s.groups[0].groupName, "Home");
    CHECK(s.groups[0].playing);
    CHECK_EQ(s.groups[0].players.size(), (size_t)2);
    CHECK_STR(s.groups[0].players[0].playerId, "kitchen");
    CHECK_STR(s.groups[0].players[0].name, "Kitchen speaker");
    CHECK_STR(s.groups[0].players[1].name, "hall");  // no name known: the id
    CHECK(s.groups[0].players[0].removable);
    CHECK_EQ(s.pending.size(), (size_t)3);
    for (const sp::PendingPlayer& p : s.pending) CHECK(!p.error);
    CHECK(s.supportedCommands == std::vector<std::string>({"add_player", "remove_player"}));
}

TEST(group_manager_a_player_that_failed_is_pending_with_the_reason) {
    std::vector<GroupPlayerView> v = {view("a", "error", "the player did not accept the WebSocket"), view("b", "waiting to connect again", "cannot connect to 10.0.0.9"),
                                      view("c", "waiting to connect again"), view("d", "error")};
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, v);
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK(s.groups.empty());
    CHECK_EQ(s.pending.size(), (size_t)4);
    CHECK(s.pending[0].error);
    CHECK_STR(s.pending[0].errorText, "the player did not accept the WebSocket");
    CHECK(s.pending[1].error);  // an unreachable player is told, the next try is still to come
    CHECK_STR(s.pending[1].errorText, "cannot connect to 10.0.0.9");
    CHECK(!s.pending[2].error);  // waiting to try again, nothing failed yet
    CHECK(s.pending[3].error);
    CHECK(!s.pending[3].errorText.empty());  // an error always has its text
}

TEST(group_manager_a_player_that_is_not_in_the_group_is_not_listed) {
    std::vector<GroupPlayerView> v = {view("a", "ready"), view("b", "not in the group")};
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, v);
    CHECK_EQ(s.groups[0].players.size(), (size_t)1);
    CHECK(s.pending.empty());
}

TEST(group_manager_texts_are_cut_to_the_limits_of_the_role_on_a_character_boundary) {
    std::string longName;
    for (int i = 0; i < 40; i++) longName += "\xC3\xA4";  // 80 bytes
    std::vector<GroupPlayerView> v = {view("a", "ready", "", longName.c_str()), view("b", "error", std::string(400, 'e').c_str())};
    sp::GroupManagerState s = mr::groupManagerState(kGroup, longName, false, v);
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK_EQ(s.groups[0].groupName.size(), (size_t)64);
    CHECK_EQ(s.groups[0].players[0].name.size(), (size_t)64);
    CHECK_EQ(s.pending[0].errorText.size(), (size_t)255);
}

TEST(group_manager_add_is_not_offered_when_the_players_are_all_there) {
    std::vector<GroupPlayerView> v;
    for (int i = 0; i < 8; i++) v.push_back(view(("p" + std::to_string(i)).c_str(), "ready"));
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, v);
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK(s.supportedCommands == std::vector<std::string>({"remove_player"}));
}

TEST(group_manager_more_than_eight_players_in_the_list_never_break_the_state) {
    std::vector<GroupPlayerView> v;
    for (int i = 0; i < 11; i++) v.push_back(view(("p" + std::to_string(i)).c_str(), "ready"));
    CHECK_STR(sp::validateGroupState(mr::groupManagerState(kGroup, "Home", false, v)), "");
}

TEST(group_manager_two_players_with_one_id_are_listed_once) {
    std::vector<GroupPlayerView> v = {view("a", "ready"), view("a", "connecting")};
    CHECK_STR(sp::validateGroupState(mr::groupManagerState(kGroup, "Home", false, v)), "");
}

// ------------------------------------------------------------------ the commands

TEST(group_manager_add_player_makes_a_manual_player_and_chooses_it) {
    mr::Settings s;
    GroupCommand c = addCmd("192.168.1.40", 8928);
    c.name = "Garage";
    c.path = "/sp";
    CHECK(mr::applyGroupCommand(c, kGroup, {}, s));
    CHECK(s.players == std::vector<std::string>({"192.168.1.40"}));
    CHECK_EQ(s.manualPlayers.size(), (size_t)1);
    CHECK_STR(s.manualPlayers[0].id, "192.168.1.40");
    CHECK_STR(s.manualPlayers[0].host, "192.168.1.40");
    CHECK_EQ(s.manualPlayers[0].port, 8928);
    CHECK_STR(s.manualPlayers[0].path, "/sp");
    CHECK_STR(s.manualPlayers[0].name, "Garage");
}

TEST(group_manager_the_id_of_a_player_is_its_host_in_lower_case_and_the_path_has_a_default) {
    mr::Settings s;
    CHECK(mr::applyGroupCommand(addCmd("Garage.Local", 9000), kGroup, {}, s));
    CHECK_STR(s.players[0], "garage.local");
    CHECK_STR(s.manualPlayers[0].host, "Garage.Local");  // as sent: it is dialled
    CHECK_STR(s.manualPlayers[0].path, "/sendspin");
}

TEST(group_manager_add_player_is_ignored_when_it_cannot_work) {
    mr::Settings s;
    CHECK(mr::applyGroupCommand(addCmd("a"), kGroup, {}, s));
    CHECK(!mr::applyGroupCommand(addCmd("a"), kGroup, {}, s));  // already in the group
    CHECK(!mr::applyGroupCommand(addCmd("A"), kGroup, {}, s));  // the same id
    CHECK(!mr::applyGroupCommand(addCmd(std::string(64, 'h').c_str()), kGroup, {}, s));  // an id of more than 63 bytes
    CHECK_EQ(s.players.size(), (size_t)1);
    mr::Settings full;
    for (int i = 0; i < 8; i++) full.players.push_back("p" + std::to_string(i));
    CHECK(!mr::applyGroupCommand(addCmd("new"), kGroup, {}, full));  // max_players
    CHECK_EQ(full.players.size(), (size_t)8);
}

TEST(group_manager_adding_a_player_that_is_already_chosen_is_ignored) {
    mr::Settings s;
    s.players.push_back("kitchen");  // chosen in the web page, found by mDNS
    CHECK(!mr::applyGroupCommand(addCmd("kitchen"), kGroup, {}, s));
}

TEST(group_manager_the_one_group_rule_of_add_player) {
    std::vector<GroupPlayerView> running = {view("x", "ready")};  // the group exists
    mr::Settings s;
    CHECK(!mr::applyGroupCommand(addCmd("a"), kGroup, running, s));  // no group_id: a new group, but the server runs one
    CHECK(mr::applyGroupCommand(addCmd("a", 8928, true), kGroup, running, s));  // its group
    GroupCommand other = addCmd("b", 8928, true);
    other.groupId = "ICEiIyQlJicoKSorLC0uLzAxMjM0NTY3ODk6Ozw9Pj8";
    CHECK(!mr::applyGroupCommand(other, kGroup, running, s));  // another group: it would be a second one
    // no player is connected: there is no group, so the player makes it, with or without a group_id
    mr::Settings t, u;
    std::vector<GroupPlayerView> pendingOnly = {view("x", "connecting")};
    CHECK(mr::applyGroupCommand(addCmd("a"), kGroup, pendingOnly, t));
    CHECK(mr::applyGroupCommand(other, kGroup, pendingOnly, u));
}

TEST(group_manager_remove_player_takes_it_out_of_the_group_and_forgets_its_address_and_delay) {
    mr::Settings s;
    mr::applyGroupCommand(addCmd("10.0.0.5"), kGroup, {}, s);
    s.players.push_back("kitchen");
    s.playerDelays["10.0.0.5"] = 300;
    s.playerDelays["kitchen"] = 100;
    CHECK(mr::applyGroupCommand(removeCmd("10.0.0.5"), kGroup, {}, s));
    CHECK(s.players == std::vector<std::string>({"kitchen"}));
    CHECK(s.manualPlayers.empty());
    CHECK(s.playerDelays.count("10.0.0.5") == 0);
    CHECK(s.playerDelays.count("kitchen") == 1);
    CHECK(mr::applyGroupCommand(removeCmd("kitchen"), kGroup, {}, s));  // one that mDNS found
    CHECK(s.players.empty());
    CHECK(!mr::applyGroupCommand(removeCmd("kitchen"), kGroup, {}, s));  // not there any more
    CHECK(!mr::applyGroupCommand(removeCmd("nobody"), kGroup, {}, s));
}

TEST(group_manager_the_other_commands_are_not_offered_and_change_nothing) {
    mr::Settings s;
    GroupCommand move;
    move.kind = GroupCommand::Kind::MovePlayer;
    move.playerId = "a";
    GroupCommand rename;
    rename.kind = GroupCommand::Kind::RenameGroup;
    rename.hasGroupId = true;
    rename.groupId = kGroup;
    rename.groupName = "x";
    CHECK(!mr::applyGroupCommand(move, kGroup, {}, s));
    CHECK(!mr::applyGroupCommand(rename, kGroup, {}, s));
}

// ------------------------------------------------------------------ the same device twice

namespace {
GroupPlayerView known(const char* id, const char* address, bool selected, const char* state = "not in the group") {
    GroupPlayerView v;
    v.id = id;
    v.address = address;
    v.selected = selected;
    v.state = state;
    return v;
}
}  // namespace

TEST(group_manager_a_player_that_mdns_found_is_chosen_by_its_own_id_when_a_controller_adds_its_address) {
    std::vector<GroupPlayerView> current = {known("esp-speaker", "192.168.1.20", false)};
    mr::Settings s;
    CHECK(mr::applyGroupCommand(addCmd("192.168.1.20"), kGroup, current, s));
    CHECK(s.players == std::vector<std::string>({"esp-speaker"}));  // the player the server knows, not a second entry for the same device
    CHECK(s.manualPlayers.empty());
}

TEST(group_manager_adding_the_address_of_a_player_that_is_chosen_already_is_ignored) {
    std::vector<GroupPlayerView> current = {known("esp-speaker", "192.168.1.20", true, "ready")};
    mr::Settings s;
    s.players.push_back("esp-speaker");
    CHECK(!mr::applyGroupCommand(addCmd("192.168.1.20", 8928, true), kGroup, current, s));  // with the group named, so that only the duplicate is what refuses it
    CHECK_EQ(s.players.size(), (size_t)1);
    CHECK(s.manualPlayers.empty());
}

TEST(group_manager_the_address_is_compared_without_regard_to_case_and_a_new_address_still_makes_a_manual_player) {
    std::vector<GroupPlayerView> current = {known("a", "Printer.local", false)};
    mr::Settings s;
    CHECK(mr::applyGroupCommand(addCmd("printer.LOCAL"), kGroup, current, s));
    CHECK(s.players == std::vector<std::string>({"a"}));
    mr::Settings t;
    CHECK(mr::applyGroupCommand(addCmd("192.168.1.99"), kGroup, current, t));
    CHECK_EQ(t.manualPlayers.size(), (size_t)1);
}

TEST(group_manager_choosing_a_found_player_obeys_the_room_and_the_group_rules) {
    std::vector<GroupPlayerView> current = {known("esp-speaker", "192.168.1.20", false), view("x", "ready")};
    mr::Settings s;
    CHECK(!mr::applyGroupCommand(addCmd("192.168.1.20"), kGroup, current, s));  // a group runs: the player has to name it
    CHECK(mr::applyGroupCommand(addCmd("192.168.1.20", 8928, true), kGroup, current, s));
    mr::Settings full;
    for (int i = 0; i < 8; i++) full.players.push_back("p" + std::to_string(i));
    CHECK(!mr::applyGroupCommand(addCmd("192.168.1.20", 8928, true), kGroup, current, full));
}

TEST(group_manager_players_that_are_not_chosen_are_not_in_the_state) {
    std::vector<GroupPlayerView> v = {known("esp-speaker", "192.168.1.20", false), view("kitchen", "ready")};
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, v);
    CHECK_EQ(s.groups[0].players.size(), (size_t)1);
    CHECK(s.pending.empty());
    std::vector<GroupPlayerView> w = {known("other", "192.168.1.21", false, "ready"), view("kitchen", "ready")};  // whatever its link says, a player that is not chosen is not listed
    CHECK_EQ(mr::groupManagerState(kGroup, "Home", false, w).groups[0].players.size(), (size_t)1);
}

// ------------------------------------------------------------------ the speaker of the server itself

namespace {
GroupPlayerView localSpeaker(bool on, const char* state = "ready", const char* address = "192.168.1.5") {
    GroupPlayerView v;
    v.id = mr::kLocalPlayerId;
    v.name = "Server (this device)";
    v.address = address;
    v.selected = on;
    v.state = on ? state : "not in the group";
    return v;
}
}  // namespace

TEST(group_manager_the_speaker_of_the_server_is_a_player_of_the_group_that_can_be_removed) {
    std::vector<GroupPlayerView> v = {localSpeaker(true), view("kitchen", "ready")};
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, v);
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK_EQ(s.groups[0].players.size(), (size_t)2);
    CHECK_STR(s.groups[0].players[0].playerId, "local");
    CHECK(s.groups[0].players[0].removable);
    CHECK(s.supportedCommands == std::vector<std::string>({"add_player", "remove_player"}));
}

TEST(group_manager_removing_the_local_player_switches_the_speaker_of_the_server_off) {
    std::vector<GroupPlayerView> v = {localSpeaker(true)};
    mr::Settings s;
    s.localOutput = true;
    CHECK(mr::applyGroupCommand(removeCmd("local"), kGroup, v, s));
    CHECK(!s.localOutput);
    CHECK(s.players.empty());
    CHECK(!mr::applyGroupCommand(removeCmd("local"), kGroup, {localSpeaker(false)}, s));  // it is off: nothing to remove
}

TEST(group_manager_adding_the_address_of_the_server_itself_switches_its_speaker_on) {
    std::vector<GroupPlayerView> v = {localSpeaker(false)};
    mr::Settings s;
    s.localOutput = false;
    CHECK(mr::applyGroupCommand(addCmd("192.168.1.5"), kGroup, v, s));
    CHECK(s.localOutput);
    CHECK(s.players.empty());  // no link to itself
    CHECK(s.manualPlayers.empty());
    mr::Settings on;
    on.localOutput = true;
    CHECK(!mr::applyGroupCommand(addCmd("192.168.1.5"), kGroup, {localSpeaker(true)}, on));  // it plays already
}

TEST(group_manager_the_speaker_of_the_server_counts_for_the_room) {
    mr::Settings s;
    s.localOutput = true;
    for (int i = 0; i < 7; i++) s.players.push_back("p" + std::to_string(i));
    CHECK(!mr::applyGroupCommand(addCmd("192.168.1.77", 8928, true), kGroup, {localSpeaker(true)}, s));  // 7 players and the speaker are 8
    s.localOutput = false;
    CHECK(mr::applyGroupCommand(addCmd("192.168.1.77"), kGroup, {localSpeaker(false)}, s));
}

TEST(group_manager_when_the_speaker_does_not_work_it_is_pending_with_the_reason) {
    GroupPlayerView l = localSpeaker(true, "error");
    l.error = "the DAC is not ready";
    sp::GroupManagerState s = mr::groupManagerState(kGroup, "Home", false, {l});
    CHECK_STR(sp::validateGroupState(s), "");
    CHECK(s.groups.empty());
    CHECK_EQ(s.pending.size(), (size_t)1);
    CHECK(s.pending[0].error);
    CHECK_STR(s.pending[0].errorText, "the DAC is not ready");
}
