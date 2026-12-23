// Which task had a core: the firmware notes the running task at every tick; this table counts them and says who was busiest.
#include <string>

#include "check.h"
#include "cpu_profile.h"

namespace {
int a, b, c, d;  // only their addresses are used, as task handles
std::string top(mr::CpuProfile& p, int n = 4, int minPercent = 2) {
    char out[120];
    p.takeTop(out, sizeof(out), n, minPercent);
    return out;
}
}  // namespace

TEST(cpu_profile_names_the_busiest_tasks_with_their_share) {
    mr::CpuProfile p;
    for (int i = 0; i < 60; i++) p.sample(&a, "audio");
    for (int i = 0; i < 30; i++) p.sample(&b, "input");
    for (int i = 0; i < 10; i++) p.sample(&c, "IDLE1");
    CHECK_EQ(top(p), std::string("audio 60%, input 30%, IDLE1 10%"));
}

TEST(cpu_profile_takes_the_samples_since_the_last_call_only) {
    mr::CpuProfile p;
    for (int i = 0; i < 10; i++) p.sample(&a, "audio");
    CHECK_EQ(top(p), std::string("audio 100%"));
    CHECK_EQ(top(p), std::string(""));  // nothing since
    for (int i = 0; i < 4; i++) p.sample(&b, "input");
    CHECK_EQ(top(p), std::string("input 100%"));
}

TEST(cpu_profile_lists_at_most_n_tasks_and_leaves_out_the_small_ones) {
    mr::CpuProfile p;
    for (int i = 0; i < 50; i++) p.sample(&a, "a");
    for (int i = 0; i < 30; i++) p.sample(&b, "b");
    for (int i = 0; i < 19; i++) p.sample(&c, "c");
    for (int i = 0; i < 1; i++) p.sample(&d, "d");
    CHECK_EQ(top(p, 2), std::string("a 50%, b 30%"));
    for (int i = 0; i < 50; i++) p.sample(&a, "a");
    for (int i = 0; i < 49; i++) p.sample(&b, "b");
    for (int i = 0; i < 1; i++) p.sample(&d, "d");
    CHECK_EQ(top(p, 4), std::string("a 50%, b 49%"));  // d is 1 %, below the minimum
}

TEST(cpu_profile_counts_what_does_not_fit_in_the_table_as_other) {
    mr::CpuProfile p;
    static int ids[40];
    char names[40][8];
    for (int i = 0; i < 40; i++) {
        snprintf(names[i], sizeof(names[i]), "t%d", i);
        p.sample(&ids[i], names[i]);
    }
    for (int i = 0; i < 20; i++) p.sample(&ids[39], "t39");  // a task that came late: no slot
    char out[400];
    p.takeTop(out, sizeof(out), 40, 0);
    CHECK(strstr(out, "other") != nullptr);
    CHECK(strstr(out, "t0 ") != nullptr);
}

TEST(cpu_profile_one_task_keeps_its_slot_over_many_samples) {
    mr::CpuProfile p;
    for (int i = 0; i < 1000; i++) {
        p.sample(&a, "audio");
        p.sample(&b, "input");
    }
    CHECK_EQ(top(p), std::string("audio 50%, input 50%"));
}

TEST(cpu_profile_cuts_a_long_list_at_the_end_of_the_buffer_not_in_the_middle_of_a_name) {
    mr::CpuProfile p;
    for (int i = 0; i < 50; i++) p.sample(&a, "audio");
    for (int i = 0; i < 50; i++) p.sample(&b, "a_rather_long_task_name");
    char out[20];
    p.takeTop(out, sizeof(out), 4, 2);
    CHECK_EQ(std::string(out), std::string("audio 50%"));  // the second entry does not fit whole
}

TEST(cpu_profile_lists_a_task_that_has_exactly_the_minimum_share) {
    mr::CpuProfile p;
    for (int i = 0; i < 98; i++) p.sample(&a, "a");
    for (int i = 0; i < 2; i++) p.sample(&b, "b");
    CHECK_EQ(top(p, 4, 2), std::string("a 98%, b 2%"));
}

TEST(cpu_profile_an_entry_that_fills_the_buffer_exactly_is_written) {
    mr::CpuProfile p;
    for (int i = 0; i < 10; i++) p.sample(&a, "audio");
    char out[10];  // "audio 100%" is 10 characters and the end mark
    p.takeTop(out, sizeof(out), 4, 2);
    CHECK_EQ(std::string(out), std::string(""));  // 11 bytes needed: does not fit
    for (int i = 0; i < 10; i++) p.sample(&a, "audio");
    char out2[11];
    p.takeTop(out2, sizeof(out2), 4, 2);
    CHECK_EQ(std::string(out2), std::string("audio 100%"));
}

TEST(cpu_profile_the_samples_that_found_no_slot_are_not_counted_again_in_the_next_round) {
    mr::CpuProfile p;
    static int ids[30];
    for (int i = 0; i < 30; i++) p.sample(&ids[i], "t");
    char out[600];
    p.takeTop(out, sizeof(out), 40, 0);
    CHECK(strstr(out, "other") != nullptr);
    CHECK_EQ(p.takeTop(out, sizeof(out), 40, 0), (uint32_t)0);
}
