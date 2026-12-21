#include "backoff.h"
#include "check.h"

TEST(backoff_waits_two_four_eight_and_then_sixteen_seconds) {
    mr::Backoff b;
    CHECK_EQ(b.nextWaitSeconds(), 2);
    CHECK_EQ(b.nextWaitSeconds(), 4);
    CHECK_EQ(b.nextWaitSeconds(), 8);
    CHECK_EQ(b.nextWaitSeconds(), 16);
    CHECK_EQ(b.nextWaitSeconds(), 16);
    CHECK_EQ(b.nextWaitSeconds(), 16);
}

TEST(backoff_a_reset_begins_again_at_two_seconds) {
    mr::Backoff b;
    b.nextWaitSeconds();
    b.nextWaitSeconds();
    b.nextWaitSeconds();
    b.reset();
    CHECK_EQ(b.nextWaitSeconds(), 2);
    CHECK_EQ(b.nextWaitSeconds(), 4);
}

TEST(backoff_a_device_that_is_not_a_player_is_tried_again_only_every_five_minutes) {
    mr::Backoff b;
    CHECK_EQ(b.nextWaitSeconds(true), 300);
    CHECK_EQ(b.nextWaitSeconds(true), 300);
    CHECK_EQ(b.nextWaitSeconds(false), 2);  // the wait of a player that failed goes on as before: this did not use up a step
    CHECK_EQ(b.nextWaitSeconds(false), 4);
}
