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
