#include "check.h"
#include "timeline.h"

TEST(timeline_counts_frames_not_time) {
    mr::Timeline t;
    t.start(10000000, 500000, 44100);
    CHECK_EQ(t.timestampOfFrame(0), (int64_t)10500000);
    CHECK_EQ(t.timestampOfFrame(44100), (int64_t)11500000);
    // a long run does not drift: 1 hour of frames is exactly 3600 s later
    CHECK_EQ(t.timestampOfFrame((uint64_t)44100 * 3600), (int64_t)10500000 + 3600LL * 1000000);
    // 882 frames of 44.1 kHz are exactly 20 ms
    CHECK_EQ(t.timestampOfFrame(882) - t.timestampOfFrame(0), (int64_t)20000);
}

TEST(pacer_hands_out_chunks_of_20_ms_when_they_are_due) {
    mr::Pacer p;
    p.start(1000000, /*lead*/ 400000, /*rate*/ 48000, /*chunk ms*/ 20, /*send ahead*/ 300000);
    CHECK_EQ(p.chunkFrames(), (uint32_t)960);
    CHECK_EQ(p.nextTimestamp(), (int64_t)1400000);
    CHECK(!p.due(1000000));       // 1.0 s: the first chunk plays at 1.4 s and may go 0.3 s ahead: from 1.1 s
    CHECK(p.due(1100000));
    p.advance();
    CHECK_EQ(p.nextTimestamp(), (int64_t)1420000);
    CHECK(!p.due(1100000));
    CHECK(p.due(1120000));
    CHECK_EQ(p.chunksIssued(), (uint64_t)1);
}

TEST(pacer_notices_a_producer_that_is_too_late) {
    mr::Pacer p;
    p.start(0, 400000, 48000, 20, 300000);
    // the chunk plays at 0.4 s; the audio is not there until 0.45 s: it can not be played
    CHECK(!p.tooLate(100000, 100000));
    CHECK(p.tooLate(350000, 100000));  // less than 100 ms of lead is left
    CHECK(p.tooLate(450000, 0));
}

TEST(pacer_restarts_the_timeline_after_a_stall) {
    mr::Pacer p;
    p.start(0, 400000, 48000, 20, 300000);
    p.advance();
    p.advance();
    p.restart(2000000, 400000);
    CHECK_EQ(p.nextTimestamp(), (int64_t)2400000);
    CHECK_EQ(p.chunksIssued(), (uint64_t)0);
}

TEST(pacer_works_at_44100_with_chunks_that_are_whole_frames) {
    mr::Pacer p;
    p.start(0, 0, 44100, 20, 0);
    CHECK_EQ(p.chunkFrames(), (uint32_t)882);
    for (int i = 0; i < 50; i++) p.advance();
    CHECK_EQ(p.nextTimestamp(), (int64_t)1000000);  // 50 chunks: exactly one second
}
