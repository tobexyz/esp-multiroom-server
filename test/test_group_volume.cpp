#include "check.h"
#include "group_volume.h"

namespace {
mr::VolumeMember m(int volume, bool supportsVolume = true, bool muted = false, bool supportsMute = true) {
    mr::VolumeMember v;
    v.volume = volume;
    v.supportsVolume = supportsVolume;
    v.muted = muted;
    v.supportsMute = supportsMute;
    return v;
}
}  // namespace

TEST(group_volume_is_the_rounded_average_of_the_players_that_have_a_volume) {
    CHECK_EQ(mr::groupVolume({m(40), m(60)}), 50);
    CHECK_EQ(mr::groupVolume({m(40), m(61)}), 51);       // 50.5 rounds up
    CHECK_EQ(mr::groupVolume({m(40), m(90, false)}), 40);  // a player without a volume is left out
    CHECK_EQ(mr::groupVolume({m(10, false)}), 100);        // nobody has a volume: 100
    CHECK_EQ(mr::groupVolume({}), 100);
}

TEST(group_mute_is_true_only_when_every_player_that_can_mute_is_muted) {
    CHECK(mr::groupMuted({m(0, true, true), m(0, true, true)}));
    CHECK(!mr::groupMuted({m(0, true, true), m(0, true, false)}));
    CHECK(mr::groupMuted({m(0, true, true), m(0, true, false, false)}));  // the one that can not mute does not count
    CHECK(!mr::groupMuted({m(0, true, false, false)}));                    // nobody can mute: false
    CHECK(!mr::groupMuted({}));
}

TEST(a_new_group_volume_moves_every_player_by_the_same_amount) {
    std::vector<int> v = mr::applyGroupVolume({m(40), m(60)}, 70);  // the average 50 goes up by 20
    CHECK_EQ(v[0], 60);
    CHECK_EQ(v[1], 80);
    v = mr::applyGroupVolume({m(40), m(60)}, 30);
    CHECK_EQ(v[0], 20);
    CHECK_EQ(v[1], 40);
}

TEST(what_a_player_can_not_take_goes_to_the_others) {
    // 90 and 50, wanted 90 (now 70): +20 would make 110 and 70; the 10 that the first can not take go to the second: 100 and 80, the average is 90
    std::vector<int> v = mr::applyGroupVolume({m(90), m(50)}, 90);
    CHECK_EQ(v[0], 100);
    CHECK_EQ(v[1], 80);
    // and downwards: 10 and 50, wanted 10 (now 30): -20 makes -10 and 30; the 10 go to the second: 0 and 20
    v = mr::applyGroupVolume({m(10), m(50)}, 10);
    CHECK_EQ(v[0], 0);
    CHECK_EQ(v[1], 20);
}

TEST(when_everybody_is_at_a_limit_the_result_is_as_close_as_it_gets) {
    std::vector<int> v = mr::applyGroupVolume({m(100), m(100)}, 100);
    CHECK_EQ(v[0], 100);
    CHECK_EQ(v[1], 100);
    v = mr::applyGroupVolume({m(80), m(100)}, 100);  // the first goes to 100, the second can not go further
    CHECK_EQ(v[0], 100);
    CHECK_EQ(v[1], 100);
    v = mr::applyGroupVolume({m(5), m(5)}, 0);
    CHECK_EQ(v[0], 0);
    CHECK_EQ(v[1], 0);
}

TEST(players_without_a_volume_get_no_new_value_and_the_result_is_rounded) {
    std::vector<int> v = mr::applyGroupVolume({m(40), m(33, false), m(60)}, 51);  // average 50, +1
    CHECK_EQ(v[0], 41);
    CHECK_EQ(v[1], 33);  // unchanged
    CHECK_EQ(v[2], 61);
    v = mr::applyGroupVolume({m(10), m(11)}, 11);  // average 10.5 (10 or 11), the delta is 0.5: 10.5 and 11.5 round to 11 and 12 (not above the total)
    CHECK(v[0] >= 10 && v[0] <= 11);
    CHECK(v[1] >= 11 && v[1] <= 12);
    // nobody has a volume: nothing changes
    v = mr::applyGroupVolume({m(10, false)}, 50);
    CHECK_EQ(v[0], 10);
}
