#include "check.h"
#include "stream_engine.h"

namespace {

struct Member : mr::ChunkMember {
    struct Got {
        int64_t timestamp;
        size_t len;
        uint8_t first;
    };
    int starts = 0, clears = 0, ends = 0;
    sp::PcmFormat format;
    std::vector<Got> chunks;
    bool accept = true;
    bool onStart(const sp::PcmFormat& f) override {
        starts++;
        format = f;
        return accept;
    }
    void onChunk(int64_t ts, const uint8_t* pcm, size_t len) override { chunks.push_back({ts, len, pcm[0]}); }
    void onClear() override { clears++; }
    void onEnd() override { ends++; }
};

// one second of 48 kHz stereo 16 bit, each 20 ms chunk starting with its number
void fillRing(mr::ByteRing& ring, int chunks) {
    for (int i = 0; i < chunks; i++) {
        std::vector<uint8_t> c(3840, (uint8_t)i);
        ring.write(c.data(), c.size());
    }
}

mr::StreamEngine::Config config() {
    mr::StreamEngine::Config c;
    c.leadMicros = 400000;
    c.sendAheadMicros = 300000;
    c.minLeadMicros = 100000;
    c.chunkMs = 20;
    c.prefillMs = 200;
    return c;
}
}  // namespace

TEST(engine_waits_for_a_prefill_then_starts_the_stream) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member m;
    e.addMember(&m);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    e.tick(1000000);
    CHECK_EQ(m.starts, 0);  // nothing to play
    fillRing(ring, 5);      // 100 ms: not enough
    e.tick(1000000);
    CHECK_EQ(m.starts, 0);
    fillRing(ring, 5);      // 200 ms
    e.tick(1000000);
    CHECK_EQ(m.starts, 1);
    CHECK_EQ(m.format.sampleRate, 48000);
    CHECK(e.running());
}

TEST(engine_sends_chunks_with_timestamps_when_they_are_due) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member m;
    e.addMember(&m);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 50);  // one second
    int64_t now = 10000000;
    e.tick(now);  // starts: the first chunk plays at now + 0.4 s and may go from now + 0.1 s
    CHECK(m.chunks.empty());
    now += 100000;
    e.tick(now);
    CHECK(!m.chunks.empty());
    CHECK_EQ(m.chunks[0].timestamp, (int64_t)10400000);
    CHECK_EQ(m.chunks[0].len, (size_t)3840);
    CHECK_EQ(m.chunks[0].first, (uint8_t)0);
    // every chunk is 20 ms after the one before and nothing is further ahead than 0.3 s
    for (size_t i = 1; i < m.chunks.size(); i++) CHECK_EQ(m.chunks[i].timestamp - m.chunks[i - 1].timestamp, (int64_t)20000);
    CHECK(m.chunks.back().timestamp <= now + 300000);
    // time passes: the rest follows, in order, without a gap
    for (int i = 0; i < 100; i++) {
        now += 20000;
        e.tick(now);
    }
    CHECK_EQ(m.chunks.size(), (size_t)50);
    for (size_t i = 0; i < m.chunks.size(); i++) {
        CHECK_EQ(m.chunks[i].timestamp, (int64_t)(10400000 + (int64_t)i * 20000));
        CHECK_EQ(m.chunks[i].first, (uint8_t)i);
    }
}

TEST(engine_gives_every_member_the_same_chunks) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member a, b;
    e.addMember(&a);
    e.addMember(&b);
    e.setFormat(sp::PcmFormat{44100, 2, 16});
    for (int i = 0; i < 20; i++) {
        std::vector<uint8_t> c(3528, (uint8_t)i);  // 20 ms at 44.1 kHz
        ring.write(c.data(), c.size());
    }
    int64_t now = 0;
    for (int i = 0; i < 40; i++) {
        e.tick(now);
        now += 20000;
    }
    CHECK_EQ(a.chunks.size(), b.chunks.size());
    CHECK(a.chunks.size() >= 10);
    CHECK_EQ(a.chunks[3].timestamp, b.chunks[3].timestamp);
    CHECK_EQ(a.chunks[0].len, (size_t)3528);
}

TEST(engine_clears_and_buffers_again_when_the_producer_stalls) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member m;
    e.addMember(&m);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 12);
    int64_t now = 0;
    e.tick(now);
    for (int i = 0; i < 30; i++) {  // the ring runs dry after 12 chunks
        now += 20000;
        e.tick(now);
    }
    CHECK_EQ(m.chunks.size(), (size_t)12);
    CHECK_EQ(m.clears, 1);  // the players got a clear when the next chunk could not be played in time
    CHECK(!e.running());    // back to buffering
    fillRing(ring, 12);
    e.tick(now);
    CHECK_EQ(m.starts, 2);  // a new timeline
    CHECK(e.running());
}

TEST(engine_stop_ends_the_stream_and_a_member_that_refuses_gets_nothing) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member ok, no;
    no.accept = false;
    e.addMember(&ok);
    e.addMember(&no);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 30);
    int64_t now = 0;
    for (int i = 0; i < 20; i++) {
        e.tick(now);
        now += 20000;
    }
    CHECK(!ok.chunks.empty());
    CHECK(no.chunks.empty());
    e.stop();
    CHECK_EQ(ok.ends, 1);
    CHECK(!e.running());
    CHECK_EQ(ring.size(), (size_t)0);
}

TEST(engine_restarts_when_the_format_changes) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member m;
    e.addMember(&m);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 12);
    e.tick(0);
    CHECK_EQ(m.starts, 1);
    e.setFormat(sp::PcmFormat{44100, 2, 16});
    CHECK(!e.running());
    CHECK_EQ(m.clears, 1);
    CHECK_EQ(ring.size(), (size_t)0);  // the audio of the old format is gone
}

TEST(engine_a_member_that_joins_a_running_stream_gets_the_chunks_from_then_on) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member first;
    e.addMember(&first);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 20);
    e.tick(1000000);
    e.tick(1100000);
    CHECK(e.running());
    CHECK(first.chunks.size() > 0);
    Member late;
    e.addMember(&late);
    e.joinMember(&late);  // the stream runs: the member starts now
    CHECK_EQ(late.starts, 1);
    CHECK_EQ(late.format.sampleRate, 48000);
    fillRing(ring, 20);
    e.tick(1300000);
    CHECK(late.chunks.size() > 0);
    // the same grid as the first one: the timestamps of the late member are timestamps the first one got too
    for (const auto& c : late.chunks) {
        bool same = false;
        for (const auto& f : first.chunks) same = same || f.timestamp == c.timestamp;
        CHECK(same);
    }
}

TEST(engine_a_member_that_joins_while_nothing_runs_waits_for_the_next_start) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member m;
    e.addMember(&m);
    e.joinMember(&m);  // no stream: nothing to join
    CHECK_EQ(m.starts, 0);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 10);
    e.tick(1000000);
    CHECK_EQ(m.starts, 1);
}

TEST(engine_a_member_that_refuses_the_format_when_it_joins_gets_no_chunks) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine e(ring, config());
    Member a;
    e.addMember(&a);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 20);
    e.tick(1000000);
    Member refuses;
    refuses.accept = false;
    e.addMember(&refuses);
    e.joinMember(&refuses);
    CHECK_EQ(refuses.starts, 1);
    fillRing(ring, 20);
    e.tick(1300000);
    CHECK(refuses.chunks.empty());
}

// The buffer at the players: with the lead and the send-ahead of the setting (bufferMs), a chunk is out that long before it plays, so that a stall of the network that is
// shorter than that is not heard.
TEST(engine_with_a_long_buffer_sends_every_chunk_that_long_before_it_plays) {
    mr::ByteRing ring(1 << 20);
    mr::StreamEngine::Config c = config();
    c.leadMicros = 1500000;
    c.sendAheadMicros = 1500000;
    mr::StreamEngine e(ring, c);
    Member m;
    e.addMember(&m);
    e.setFormat(sp::PcmFormat{48000, 2, 16});
    fillRing(ring, 100);  // two seconds
    int64_t now = 10000000;
    e.tick(now);
    for (int i = 0; i < 40; i++) {
        now += 20000;
        e.tick(now);
    }
    CHECK(m.chunks.size() > 30);
    CHECK_EQ(m.chunks[0].timestamp, (int64_t)11500000);  // the first sound is 1.5 s after the start
    for (const Member::Got& g : m.chunks) CHECK(g.timestamp - now <= 1500000);  // never more ahead than the buffer
    CHECK(m.chunks.back().timestamp - now >= 1500000 - 20000);                  // and the newest chunk is that far ahead, not less (it is the buffer that is full)
}
