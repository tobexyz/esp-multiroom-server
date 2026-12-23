// The speaker of the board as a member of the group: when it is set up (at the start, only if it is switched on in the settings: the I2S channel with its buffers, the task and the DAC
// take about 10 KB of the internal memory) and what the group page says about it.
#include "check.h"
#include "local_output_state.h"

TEST(local_output_is_set_up_at_the_start_only_when_it_is_switched_on) {
    CHECK(mr::localOutputStartsAtBoot(true));
    CHECK(!mr::localOutputStartsAtBoot(false));
}

TEST(local_output_switched_off_is_not_in_the_group_whatever_the_dac_does) {
    for (int started = 0; started < 2; started++) {
        for (int ready = 0; ready < 2; ready++) {
            for (int running = 0; running < 2; running++) {
                mr::LocalOutputView v = mr::localOutputView(false, started != 0, ready != 0, running != 0);
                CHECK_STR(v.state, "not in the group");
                CHECK_STR(v.error, "");
            }
        }
    }
}

TEST(local_output_switched_on_after_the_start_says_that_it_needs_a_restart) {
    mr::LocalOutputView v = mr::localOutputView(true, false, false, false);
    CHECK_STR(v.state, "restart needed");
    CHECK(v.error.find("restart") != std::string::npos);
    mr::LocalOutputView w = mr::localOutputView(true, false, true, true);  // not started: the other values do not matter
    CHECK_STR(w.state, "restart needed");
}

TEST(local_output_that_is_up_is_ready_or_streaming) {
    CHECK_STR(mr::localOutputView(true, true, true, false).state, "ready");
    CHECK_STR(mr::localOutputView(true, true, true, true).state, "streaming");
    CHECK_STR(mr::localOutputView(true, true, true, true).error, "");
}

TEST(local_output_started_but_without_a_dac_is_an_error) {
    mr::LocalOutputView v = mr::localOutputView(true, true, false, true);
    CHECK_STR(v.state, "error");
    CHECK_STR(v.error, "the DAC is not ready");
}
