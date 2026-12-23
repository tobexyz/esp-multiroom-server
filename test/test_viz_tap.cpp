// The tap between the stream engine and the visualizer connections: it analyses the audio only while a connection wants frames, notices a jump in the audio, and tells
// the connections whether the group plays.
#include <cmath>

#include "check.h"
#include "viz_tap.h"

namespace {

struct NoLock : mr::FeedLock {
    int locks = 0, held = 0;
    void lock() override {
        locks++;
        held++;
    }
    void unlock() override { held--; }
};

struct HeapMemory : mr::VizMemory {
    std::vector<std::vector<float>> blocks;
    bool fail = false;
    int asked = 0;
    void* get(size_t bytes) override {
        asked++;
        if (fail) return nullptr;
        blocks.emplace_back(bytes / 4 + 4);
        return blocks.back().data();
    }
};

/// A stream that is asked for loudness only, and a sink that records what the feed sends.
struct Out : sp::VizOut {
    sp::VizClientState st;
    int frames = 0, starts = 0, ends = 0, clears = 0;
    int lastLoud = -1, lastHz = -1;  // the values of the last loudness and f_peak frames
    Out() {
        st.known = true;
        st.available = true;
        st.request.loudness = true;
        st.request.spectrum = false;
        st.request.peak = false;
        st.request.rateMax = 50;
    }
    bool active() override { return true; }
    const sp::VizClientState& state() override { return st; }
    bool start(const sp::VizServerConfig&) override {
        starts++;
        return true;
    }
    bool send(uint8_t type, int64_t, const std::vector<uint8_t>& body) override {
        frames++;
        if (type == sp::kVizLoudness) lastLoud = (body[8] << 8) | body[9];
        if (type == sp::kVizFPeak) lastHz = (body[8] << 8) | body[9];
        return true;
    }
    void clear() override { clears++; }
    void end() override { ends++; }
};

std::vector<uint8_t> chunk(int rate, long& sample, double amp = 0.5) {
    int n = rate / 50;
    std::vector<uint8_t> pcm((size_t)n * 4);
    for (int i = 0; i < n; i++) {
        int16_t v = (int16_t)lrint(amp * 32767.0 * sin(2 * M_PI * 1000.0 * sample++ / rate));
        memcpy(&pcm[(size_t)i * 4], &v, 2);
        memcpy(&pcm[(size_t)i * 4 + 2], &v, 2);
    }
    return pcm;
}

const sp::PcmFormat k48{48000, 2, 16};

}  // namespace

TEST(viztap_a_stream_makes_the_group_play_and_its_end_stops_it) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    CHECK(!tap.playing());
    CHECK(tap.onStart(k48));
    CHECK(tap.playing());
    tap.onEnd();
    CHECK(!tap.playing());
    CHECK(tap.onStart(k48));
    tap.onClear();  // the producer was too late: the group does not play until the stream starts again
    CHECK(!tap.playing());
}

TEST(viztap_nothing_is_analysed_while_no_connection_wants_frames) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    tap.onStart(k48);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1000000, c.data(), c.size());
    CHECK_EQ(tap.analysed(), (uint32_t)0);
    // the feed starts a stream: the chunks are analysed from then on
    Out out;
    feed.pump(out, tap.playing());
    CHECK(feed.wantsFrames());
    tap.onChunk(1020000, c.data(), c.size());
    CHECK_EQ(tap.analysed(), (uint32_t)1);
    feed.pump(out, tap.playing());
    CHECK_EQ(out.frames, 1);
}

TEST(viztap_the_memory_of_the_analysis_is_asked_for_once_per_rate_and_only_when_needed) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    CHECK_EQ(mem.asked, 0);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    for (int i = 0; i < 5; i++) tap.onChunk(1000000 + i * 20000, c.data(), c.size());
    CHECK_EQ(mem.asked, 1);
    tap.onEnd();
    tap.onStart(k48);  // the same rate again: the memory is kept
    for (int i = 0; i < 5; i++) tap.onChunk(5000000 + i * 20000, c.data(), c.size());
    CHECK_EQ(mem.asked, 1);
    tap.onEnd();
    tap.onStart(sp::PcmFormat{44100, 2, 16});  // another rate: the area is made for it (the bigger of the two stays)
    long s2 = 0;
    std::vector<uint8_t> c2 = chunk(44100, s2);
    tap.onChunk(9000000, c2.data(), c2.size());
    CHECK(mem.asked <= 2);
    CHECK_EQ(tap.analysed(), (uint32_t)11);
}

TEST(viztap_a_chunk_that_does_not_follow_the_one_before_is_a_jump_and_clears_the_connections) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1000000, c.data(), c.size());
    tap.onChunk(1020000, c.data(), c.size());  // exactly where the first ended
    feed.pump(out, true);
    CHECK_EQ(out.clears, 0);
    tap.onChunk(3000000, c.data(), c.size());  // a seek
    feed.pump(out, true);
    CHECK_EQ(out.clears, 1);
    // a gap of a millisecond is no jump (the timestamps are counted in frames, but the engine's clock rounds)
    tap.onChunk(3020000 + 1000, c.data(), c.size());
    feed.pump(out, true);
    CHECK_EQ(out.clears, 1);
}

TEST(viztap_a_connection_that_starts_a_stream_in_the_middle_of_the_audio_gets_no_clear) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    tap.onStart(k48);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    for (int i = 0; i < 10; i++) tap.onChunk(1000000 + i * 20000, c.data(), c.size());  // nobody wants frames
    Out out;
    feed.pump(out, true);
    tap.onChunk(1200000, c.data(), c.size());
    tap.onChunk(1220000, c.data(), c.size());
    feed.pump(out, true);
    CHECK_EQ(out.clears, 0);
    CHECK_EQ(out.frames, 2);
}

TEST(viztap_a_format_the_analysis_does_not_take_is_left_alone) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    feed.pump(out, true);
    CHECK(tap.onStart(sp::PcmFormat{48000, 1, 16}));
    CHECK(tap.playing());  // the group plays, there is just nothing to show
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1000000, c.data(), c.size() / 2);
    CHECK_EQ(tap.analysed(), (uint32_t)0);
    CHECK(tap.onStart(sp::PcmFormat{48000, 2, 24}));
    tap.onChunk(1000000, c.data(), c.size());
    CHECK_EQ(tap.analysed(), (uint32_t)0);
    CHECK(tap.onStart(sp::PcmFormat{4000, 2, 16}));
    tap.onChunk(1000000, c.data(), c.size());
    CHECK_EQ(tap.analysed(), (uint32_t)0);
}

TEST(viztap_no_memory_means_no_frames_and_no_crash) {
    NoLock lock;
    HeapMemory mem;
    mem.fail = true;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1000000, c.data(), c.size());
    feed.pump(out, true);
    CHECK_EQ(tap.analysed(), (uint32_t)0);
    CHECK_EQ(out.frames, 0);
    CHECK(tap.playing());
}

TEST(viztap_a_connection_that_was_removed_is_not_touched_again_and_the_lock_is_released) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed a, b;
    tap.add(&a);
    tap.add(&b);
    tap.add(&a);  // twice: once
    Out oa, ob;
    tap.onStart(k48);
    a.pump(oa, true);
    b.pump(ob, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1000000, c.data(), c.size());
    a.pump(oa, true);
    b.pump(ob, true);
    CHECK_EQ(oa.frames, 1);
    CHECK_EQ(ob.frames, 1);
    tap.remove(&a);
    tap.onChunk(1020000, c.data(), c.size());
    a.pump(oa, true);
    b.pump(ob, true);
    CHECK_EQ(oa.frames, 1);  // nothing more for the one that left
    CHECK_EQ(ob.frames, 2);
    CHECK_EQ(lock.held, 0);
}

TEST(viztap_after_a_pause_in_the_analysis_the_history_starts_again_and_no_clear_is_sent) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    for (int i = 0; i < 10; i++) {  // loud
        std::vector<uint8_t> c = chunk(48000, s, 0.9);
        tap.onChunk(1000000 + i * 20000, c.data(), c.size());
        feed.pump(out, true);
    }
    CHECK(sp::VizAnalyzer::dbOfLevel(out.lastLoud) > -6.0);
    feed.pump(out, false);  // the display went away: the stream ends
    CHECK_EQ(out.ends, 1);
    for (int i = 0; i < 25; i++) {  // the audio goes on, unanalysed
        std::vector<uint8_t> c = chunk(48000, s, 0.9);
        tap.onChunk(1200000 + i * 20000, c.data(), c.size());
    }
    feed.pump(out, true);
    for (int i = 0; i < 1; i++) {  // and now one chunk of silence: nothing of the loud audio before the pause is in the values (the window is two chunks)
        std::vector<uint8_t> c(3840, 0);
        tap.onChunk(1700000 + i * 20000, c.data(), c.size());
        feed.pump(out, true);
    }
    CHECK(sp::VizAnalyzer::dbOfLevel(out.lastLoud) < -50.0);
    CHECK_EQ(out.clears, 0);
}

TEST(viztap_a_stream_at_another_rate_is_analysed_at_that_rate) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    out.st.request.fPeak = true;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    for (int i = 0; i < 12; i++) {
        std::vector<uint8_t> c = chunk(48000, s);
        tap.onChunk(1000000 + i * 20000, c.data(), c.size());
        feed.pump(out, true);
    }
    CHECK(abs(out.lastHz - 1000) <= 8);
    tap.onEnd();
    feed.pump(out, false);
    tap.onStart(sp::PcmFormat{44100, 2, 16});
    feed.pump(out, true);
    long s2 = 0;
    for (int i = 0; i < 12; i++) {
        std::vector<uint8_t> c = chunk(44100, s2);
        tap.onChunk(5000000 + i * 20000, c.data(), c.size());
        feed.pump(out, true);
    }
    CHECK(abs(out.lastHz - 1000) <= 8);  // an analyzer left at 48 kHz would say 1088
}

TEST(viztap_with_no_memory_the_memory_is_not_asked_for_again_at_every_chunk) {
    NoLock lock;
    HeapMemory mem;
    mem.fail = true;
    mr::VizTap tap(lock, mem);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    for (int i = 0; i < 5; i++) tap.onChunk(1000000 + i * 20000, c.data(), c.size());
    CHECK_EQ(mem.asked, 1);
}

// ---- the analysis on a task of its own (asynchronous mode): the stream task only copies the chunk, a worker of a low priority analyses it

namespace {
/// Says whether the lock of the tap was held when the analysis asked for its memory (the first thing the analysis of a stream does).
struct HeldMemory : HeapMemory {
    NoLock* lock = nullptr;
    int heldAtGet = -1;
    void* get(size_t bytes) override {
        heldAtGet = lock->held;
        return HeapMemory::get(bytes);
    }
};
}  // namespace

TEST(viztap_async_the_chunks_wait_in_a_queue_and_pump_makes_the_same_frames_as_the_inline_analysis) {
    NoLock lockA, lockB;
    HeapMemory memA, memB;
    mr::VizTap inlineTap(lockA, memA), queued(lockB, memB);
    queued.enableQueue(6);
    sp::VizFeed fa, fb;
    inlineTap.add(&fa);
    queued.add(&fb);
    Out oa, ob;
    inlineTap.onStart(k48);
    queued.onStart(k48);
    fa.pump(oa, true);
    fb.pump(ob, true);
    long s = 0;
    for (int i = 0; i < 5; i++) {
        std::vector<uint8_t> c = chunk(48000, s);
        inlineTap.onChunk(1000000 + i * 20000, c.data(), c.size());
        queued.onChunk(1000000 + i * 20000, c.data(), c.size());
    }
    CHECK_EQ(queued.analysed(), (uint32_t)0);  // nothing is analysed by onChunk
    CHECK_EQ(ob.frames, 0);
    int n = 0;
    while (queued.pump()) n++;
    CHECK_EQ(n, 5);
    CHECK_EQ(queued.analysed(), inlineTap.analysed());
    fa.pump(oa, true);  // the frames go out when the connection pumps
    fb.pump(ob, true);
    CHECK(oa.frames > 0);
    CHECK_EQ(ob.frames, oa.frames);
    CHECK_EQ(ob.lastLoud, oa.lastLoud);
    CHECK(!queued.pump());  // empty
}

TEST(viztap_async_the_analysis_is_made_without_the_lock_of_the_tap_inline_it_is_made_under_it) {
    // the stream task (a high priority) takes the lock for every chunk: the worker must not hold it while it analyses
    for (bool queued : {false, true}) {
        NoLock lock;
        HeldMemory mem;
        mem.lock = &lock;
        mr::VizTap tap(lock, mem);
        if (queued) tap.enableQueue(4);
        sp::VizFeed feed;
        tap.add(&feed);
        Out out;
        tap.onStart(k48);
        feed.pump(out, true);
        long s = 0;
        std::vector<uint8_t> c = chunk(48000, s);
        tap.onChunk(1000000, c.data(), c.size());
        if (queued) CHECK(tap.pump());
        CHECK_EQ(tap.analysed(), (uint32_t)1);
        CHECK_EQ(mem.heldAtGet, queued ? 0 : 1);
        CHECK_EQ(lock.held, 0);
    }
}

TEST(viztap_async_a_full_queue_drops_the_oldest_chunks_and_the_history_starts_again_without_a_clear) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    tap.enableQueue(2);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> first = chunk(48000, s);
    tap.onChunk(1000000, first.data(), first.size());
    CHECK(tap.pump());  // the worker has heard the audio so far: a hole that follows would look like a jump
    for (int i = 1; i < 6; i++) {
        std::vector<uint8_t> c = chunk(48000, s);
        tap.onChunk(1000000 + i * 20000, c.data(), c.size());
    }
    CHECK_EQ(tap.dropped(), (uint32_t)3);
    int n = 0;
    while (tap.pump()) n++;
    CHECK_EQ(n, 2);  // the newest two
    feed.pump(out, true);
    CHECK_EQ(out.clears, 0);  // a gap that was made by the tap is not a jump of the audio
    // and the audio that follows goes on
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1120000, c.data(), c.size());
    CHECK(tap.pump());
    feed.pump(out, true);
    CHECK_EQ(out.clears, 0);
}

TEST(viztap_async_nothing_is_queued_while_no_connection_wants_frames) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    tap.enableQueue(4);
    sp::VizFeed feed;
    tap.add(&feed);
    tap.onStart(k48);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    for (int i = 0; i < 3; i++) tap.onChunk(1000000 + i * 20000, c.data(), c.size());
    CHECK(!tap.pump());
    CHECK_EQ(tap.dropped(), (uint32_t)0);
    CHECK_EQ(mem.asked, 0);
}

TEST(viztap_async_a_clear_or_the_end_of_the_stream_empties_the_queue) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    tap.enableQueue(4);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    for (int i = 0; i < 3; i++) tap.onChunk(1000000 + i * 20000, c.data(), c.size());
    tap.onClear();
    CHECK(!tap.pump());
    for (int i = 0; i < 3; i++) tap.onChunk(2000000 + i * 20000, c.data(), c.size());
    tap.onEnd();
    CHECK(!tap.pump());
    CHECK_EQ(tap.analysed(), (uint32_t)0);
}

TEST(viztap_async_a_chunk_that_does_not_follow_the_one_before_is_a_jump_as_it_is_inline) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    tap.enableQueue(8);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    for (int i = 0; i < 3; i++) {
        std::vector<uint8_t> c = chunk(48000, s);
        tap.onChunk(1000000 + i * 20000, c.data(), c.size());
    }
    while (tap.pump()) {}
    feed.pump(out, true);
    CHECK_EQ(out.clears, 0);
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(9000000, c.data(), c.size());  // a seek
    CHECK(tap.pump());
    feed.pump(out, true);  // the clear goes out when the connection pumps
    CHECK_EQ(out.clears, 1);
}

TEST(viztap_async_a_stream_at_another_rate_is_analysed_at_that_rate_and_old_chunks_are_not_mixed_in) {
    NoLock lock;
    HeapMemory mem;
    mr::VizTap tap(lock, mem);
    tap.enableQueue(8);
    sp::VizFeed feed;
    tap.add(&feed);
    Out out;
    tap.onStart(k48);
    feed.pump(out, true);
    long s = 0;
    std::vector<uint8_t> c = chunk(48000, s);
    tap.onChunk(1000000, c.data(), c.size());  // queued, not yet analysed
    tap.onEnd();
    tap.onStart(sp::PcmFormat{44100, 2, 16});
    long s2 = 0;
    std::vector<uint8_t> c2 = chunk(44100, s2);
    tap.onChunk(5000000, c2.data(), c2.size());
    int n = 0;
    while (tap.pump()) n++;
    CHECK_EQ(n, 1);  // the chunk of the old stream is gone
    CHECK_EQ(tap.analysed(), (uint32_t)1);
}
