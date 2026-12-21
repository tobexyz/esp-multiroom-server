#include "buffer_plan.h"
#include "check.h"
#include "settings.h"

TEST(buffer_the_queue_of_a_player_holds_the_buffer_and_forty_chunks_more) {
    CHECK_EQ(mr::playerQueueSlots(300), 15 + 40);
    CHECK_EQ(mr::playerQueueSlots(1500), 75 + 40);
    CHECK_EQ(mr::playerQueueSlots(3000), 150 + 40);
}

TEST(buffer_the_queue_stays_within_what_a_setting_can_ask_for) {
    CHECK_EQ(mr::playerQueueSlots(0), mr::playerQueueSlots(mr::kBufferMinMs));
    CHECK_EQ(mr::playerQueueSlots(100000), mr::playerQueueSlots(mr::kBufferMaxMs));
}

TEST(buffer_setting_has_a_default_that_is_longer_than_a_stall_of_the_wifi_and_stays_within_its_limits) {
    mr::Settings s;
    CHECK_EQ(s.bufferMs, mr::kBufferDefaultMs);
    CHECK(s.bufferMs >= 1000);
    sp::Json patch;
    std::string err;
    sp::Json::parse("{\"bufferMs\":2000}", patch);
    CHECK(s.apply(patch, &err));
    CHECK_EQ(s.bufferMs, 2000);
    const char* bad[] = {"{\"bufferMs\":199}", "{\"bufferMs\":3001}", "{\"bufferMs\":\"long\"}", "{\"bufferMs\":1.5}"};
    for (const char* text : bad) {
        sp::Json p;
        sp::Json::parse(text, p);
        CHECK(!s.apply(p, &err));
        CHECK_EQ(s.bufferMs, 2000);
    }
    sp::Json back;
    sp::Json::parse(s.toJson(true).dump(), back);
    mr::Settings again;
    CHECK(again.apply(back, &err));
    CHECK_EQ(again.bufferMs, 2000);
}
