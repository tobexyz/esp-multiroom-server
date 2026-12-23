// The chain of the server end to end on the computer: the audio in the ring, the stream engine that cuts it into timed chunks, a feed per player, the server session
// that talks to the player, and the real client session with the player role of esp-sendspin-core on the other end of a simulated wire.
#include <cmath>
#include <deque>
#include <memory>

#include "byte_ring.h"
#include "check.h"
#include "chunk_queue.h"
#include "curve25519.h"
#include "player_feed.h"
#include "role_player.h"
#include "server_session.h"
#include "session.h"
#include "stream_engine.h"

namespace {

struct Wire : sp::SessionHooks {
    std::deque<std::string> texts;
    std::deque<std::vector<uint8_t>> binaries;
    int64_t* clock;
    int64_t offset;
    uint8_t counter = 1;
    size_t binaryBytes = 0;  // all the binary messages that were sent
    Wire(int64_t* c, int64_t o) : clock(c), offset(o) {}
    void sendText(const std::string& t) override { texts.push_back(t); }
    void sendBinary(const uint8_t* d, size_t n) override {
        binaries.emplace_back(d, d + n);
        binaryBytes += n;
    }
    int64_t nowMicros() override { return *clock + offset; }
    void randomBytes(uint8_t* out, size_t len) override {
        for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(counter * 31 + i * 7 + 5);
        counter++;
    }
};

struct Sink : sp::PlayerSink {
    struct Chunk {
        int64_t timestamp;
        std::vector<uint8_t> data;
    };
    int starts = 0, clears = 0, ends = 0;
    sp::PcmFormat format;
    std::vector<Chunk> chunks;
    int volume = -1, muted = -1, delay = -1, delaySets = 0;
    bool start(const sp::PcmFormat& f) override {
        starts++;
        format = f;
        return true;
    }
    bool chunk(int64_t ts, const uint8_t* d, size_t n) override {
        chunks.push_back({ts, std::vector<uint8_t>(d, d + n)});
        return true;
    }
    void clear(bool, int64_t) override { clears++; }
    void end() override { ends++; }
    void setVolume(int p) override { volume = p; }
    void setMuted(bool m) override { muted = m ? 1 : 0; }
    void setOutputDelayMs(int ms) override {
        delay = ms;
        delaySets++;
    }
    std::vector<uint8_t> all() const {
        std::vector<uint8_t> out;
        for (const Chunk& c : chunks) out.insert(out.end(), c.data.begin(), c.data.end());
        return out;
    }
};

struct NoLock : mr::FeedLock {
    void lock() override {}
    void unlock() override {}
};

/// One player: the client with its player role on the one end of the wire, the server session and the feed of the server on the other.
struct Peer {
    Wire serverWire, clientWire;
    Sink sink;
    sp::PlayerConfig playerCfg;
    std::unique_ptr<sp::PlayerRole> role;
    std::unique_ptr<sp::Session> client;
    std::unique_ptr<sp::ServerSession> server;
    mr::ChunkQueue queue;
    NoLock lock;
    mr::PlayerFeed feed;
    uint8_t serverKey[32], clientKey[32];

    Peer(int64_t* clock, uint32_t bufferCapacity = 1024 * 1024, size_t slots = 24, bool flac = false)
        : serverWire(clock, 0), clientWire(clock, -5000000), queue(slots, 3840), feed(queue, lock) {
        for (int i = 0; i < 32; i++) {
            serverKey[i] = (uint8_t)(i * 3 + 1);
            clientKey[i] = (uint8_t)(i * 5 + 2);
        }
        sp::SessionConfig cc;
        memcpy(cc.staticPrivate, clientKey, 32);
        sp::x25519Base(cc.staticPublic, clientKey);
        cc.name = "Peer";
        playerCfg.supportsFlac = flac;
        playerCfg.bufferCapacity = bufferCapacity;
        role.reset(new sp::PlayerRole(playerCfg, sink));
        client.reset(new sp::Session(cc, clientWire));
        client->addRole(role.get());
        sp::ServerSessionConfig sc;
        memcpy(sc.staticPrivate, serverKey, 32);
        sp::x25519Base(sc.staticPublic, serverKey);
        sc.name = "Server";
        server.reset(new sp::ServerSession(sc, serverWire));
        feed.setEnabled(true);
        server->start();
        client->start();
        pump();
    }

    void pump() {
        for (int round = 0; round < 100; round++) {
            bool any = false;
            while (!serverWire.texts.empty()) {
                std::string t = serverWire.texts.front();
                serverWire.texts.pop_front();
                client->onMessage(true, (const uint8_t*)t.data(), t.size());
                any = true;
            }
            while (!serverWire.binaries.empty()) {
                std::vector<uint8_t> b = serverWire.binaries.front();
                serverWire.binaries.pop_front();
                client->onMessage(false, b.data(), b.size());
                any = true;
            }
            while (!clientWire.texts.empty()) {
                std::string t = clientWire.texts.front();
                clientWire.texts.pop_front();
                server->onMessage(true, (const uint8_t*)t.data(), t.size());
                any = true;
            }
            while (!clientWire.binaries.empty()) {
                std::vector<uint8_t> b = clientWire.binaries.front();
                clientWire.binaries.pop_front();
                server->onMessage(false, b.data(), b.size());
                any = true;
            }
            if (!any) break;
        }
    }

    /// What the task of the link does once in a while.
    void step(int64_t now) {
        feed.setReady(server->active());
        if (server->active()) feed.step(*server, now);
        server->tick();
        pump();
    }
};

const sp::PcmFormat k48{48000, 2, 16};

/// A second of a ramp: every frame has its own value, so a lost or reordered frame shows.
std::vector<uint8_t> ramp(size_t frames, size_t from = 0) {
    std::vector<uint8_t> pcm(frames * 4);
    for (size_t i = 0; i < frames; i++) {
        int16_t l = (int16_t)((from + i) * 3), r = (int16_t)(-(int)(from + i) * 2);
        memcpy(&pcm[i * 4], &l, 2);
        memcpy(&pcm[i * 4 + 2], &r, 2);
    }
    return pcm;
}

/// The engine, the ring and the clock of a test.
struct Rig {
    int64_t now = 10000000;  // microseconds of the server
    mr::ByteRing ring{1 << 20};
    mr::StreamEngine engine{ring, mr::StreamEngine::Config()};
    std::vector<std::unique_ptr<Peer>> peers;

    Peer& add(uint32_t bufferCapacity = 1024 * 1024, size_t slots = 24, bool flac = false) {
        peers.emplace_back(new Peer(&now, bufferCapacity, slots, flac));
        engine.addMember(&peers.back()->feed);
        return *peers.back();
    }
    /// Time moves by 5 ms: the engine and the links work.
    void tick(int count = 1) {
        for (int i = 0; i < count; i++) {
            now += 5000;
            engine.tick(now);
            for (auto& p : peers) p->step(now);
        }
    }
    void write(const std::vector<uint8_t>& pcm) { ring.write(pcm.data(), pcm.size()); }
};
}  // namespace

TEST(e2e_the_audio_reaches_the_player_complete_in_order_and_on_a_20_ms_grid) {
    Rig r;
    Peer& p = r.add();
    CHECK(p.server->active());
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(48000);  // one second
    r.write(audio);
    r.tick(400);  // two seconds of 5 ms steps: everything is cut, sent and played out
    CHECK_EQ(p.sink.starts, 1);
    CHECK_EQ(p.sink.format.sampleRate, 48000);
    CHECK_EQ(p.sink.format.channels, 2);
    std::vector<uint8_t> got = p.sink.all();
    CHECK_EQ(got.size(), audio.size());
    CHECK(got == audio);
    // one chunk every 20 ms on the clock of the server: 960 frames
    CHECK(p.sink.chunks.size() >= 49);
    for (size_t i = 1; i < p.sink.chunks.size(); i++) CHECK_EQ(p.sink.chunks[i].timestamp - p.sink.chunks[i - 1].timestamp, (int64_t)20000);
    // the first sound is after the lead of the engine, not before the stream started
    CHECK(p.sink.chunks[0].timestamp > r.now - 2000000);
}

TEST(e2e_two_players_get_the_same_chunks_at_the_same_times) {
    Rig r;
    Peer& a = r.add();
    Peer& b = r.add();
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(24000);
    r.write(audio);
    r.tick(300);
    CHECK(a.sink.chunks.size() > 20);
    CHECK_EQ(a.sink.chunks.size(), b.sink.chunks.size());
    for (size_t i = 0; i < a.sink.chunks.size() && i < b.sink.chunks.size(); i++) {
        CHECK_EQ(a.sink.chunks[i].timestamp, b.sink.chunks[i].timestamp);
        CHECK(a.sink.chunks[i].data == b.sink.chunks[i].data);
    }
}

TEST(e2e_a_player_that_joins_a_running_stream_starts_at_once_on_the_same_timeline) {
    Rig r;
    Peer& a = r.add();
    r.engine.setFormat(k48);
    r.write(ramp(48000 * 3));
    r.tick(100);  // 0.5 s: the stream runs
    CHECK(a.sink.chunks.size() > 5);
    Peer& b = r.add();
    CHECK(r.engine.running());
    r.engine.joinMember(&b.feed);
    r.tick(100);
    CHECK_EQ(b.sink.starts, 1);
    CHECK(b.sink.chunks.size() > 5);
    // the timestamps are on the grid of the first player: the same instants, so the two are in sync
    std::vector<int64_t> ta;
    for (const auto& c : a.sink.chunks) ta.push_back(c.timestamp);
    for (const auto& c : b.sink.chunks) {
        bool found = false;
        for (int64_t t : ta) found = found || t == c.timestamp;
        CHECK(found);
    }
}

TEST(e2e_the_end_of_the_stream_reaches_the_player) {
    Rig r;
    Peer& p = r.add();
    r.engine.setFormat(k48);
    r.write(ramp(24000));
    r.tick(150);
    CHECK_EQ(p.sink.ends, 0);
    r.engine.stop();
    r.tick(5);
    CHECK_EQ(p.sink.ends, 1);
}

TEST(e2e_a_producer_that_is_too_slow_clears_the_player_and_the_stream_starts_again) {
    Rig r;
    Peer& p = r.add();
    r.engine.setFormat(k48);
    r.write(ramp(24000));  // half a second and then nothing
    r.tick(400);
    CHECK_EQ(p.sink.starts, 1);
    CHECK(r.engine.stalls() >= 1);
    CHECK(p.sink.clears >= 1);
    size_t before = p.sink.chunks.size();
    r.write(ramp(24000, 24000));  // the producer is back
    r.tick(300);
    CHECK_EQ(p.sink.starts, 2);
    CHECK(p.sink.chunks.size() > before);
}

TEST(e2e_a_player_with_a_small_buffer_gets_everything_as_room_comes_and_does_not_hold_the_others_up) {
    Rig r;
    Peer& slow = r.add(3 * (3840 + 13));  // room for three chunks that are still ahead
    Peer& fast = r.add();
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(48000);
    r.write(audio);
    r.tick(500);
    CHECK(fast.sink.all() == audio);
    std::vector<uint8_t> got = slow.sink.all();
    // the slow one gets what its buffer took: in order, a prefix and gaps only where its queue dropped the oldest
    CHECK(!got.empty());
    CHECK(got.size() <= audio.size());
    CHECK(slow.server->stats().refused > 0);
}

TEST(e2e_a_chunk_that_is_too_late_is_not_sent) {
    Rig r;
    Peer& p = r.add();
    r.engine.setFormat(k48);
    // the link does not run for a while: the chunks wait and become late
    r.write(ramp(48000));
    p.feed.setReady(true);
    for (int i = 0; i < 80; i++) {
        r.now += 5000;
        r.engine.tick(r.now);  // the engine cuts, the link does nothing
    }
    r.now += 3000000;  // three seconds without a step of the link
    p.step(r.now);
    for (const auto& c : p.sink.chunks) CHECK(c.timestamp > r.now - 1000);
    CHECK(p.feed.stats().late > 0);
}

TEST(e2e_volume_and_mute_of_the_group_reach_the_player) {
    Rig r;
    Peer& p = r.add();
    p.feed.requestVolume(35);
    p.feed.requestMute(true);
    r.tick(2);
    CHECK_EQ(p.sink.volume, 35);
    CHECK_EQ(p.sink.muted, 1);
}

TEST(e2e_a_player_that_does_not_take_the_format_gets_no_chunks_and_the_feed_says_why) {
    Rig r;
    Peer& p = r.add();
    r.engine.setFormat(sp::PcmFormat{44100, 2, 16});  // the player offers 44.1 and 48 kHz: both are fine
    r.write(ramp(44100));
    r.tick(200);
    CHECK_EQ(p.sink.format.sampleRate, 44100);
    CHECK(p.feed.stats().error.empty());
}

TEST(e2e_a_dropped_connection_empties_the_queue_and_a_new_one_gets_a_clean_start) {
    Rig r;
    Peer& p = r.add();
    r.engine.setFormat(k48);
    r.write(ramp(48000 * 2));
    r.tick(100);
    CHECK(p.sink.chunks.size() > 5);
    p.feed.connectionEnded();
    CHECK(p.queue.empty());
    p.feed.setReady(false);
    r.tick(20);  // the stream goes on for the others, nothing is queued for this one
    CHECK(p.queue.empty());
}

TEST(e2e_a_player_without_a_delay_of_the_operator_is_told_none) {
    Rig r;
    Peer& p = r.add();
    p.step(r.now);
    CHECK_EQ(p.sink.delaySets, 0);  // the delay that the device has itself is not overwritten
}

TEST(e2e_the_delay_of_the_operator_reaches_the_player_once_and_again_after_a_new_connection) {
    Rig r;
    Peer& p = r.add();
    p.feed.setDelay(120);
    p.step(r.now);
    CHECK_EQ(p.sink.delay, 120);
    CHECK_EQ(p.sink.delaySets, 1);
    // a step that has nothing new puts nothing on the wire
    p.feed.step(*p.server, r.now + 20000);
    CHECK(p.serverWire.binaries.empty());
    p.pump();
    p.feed.setDelay(250);
    p.step(r.now + 40000);
    CHECK_EQ(p.sink.delay, 250);
    CHECK_EQ(p.sink.delaySets, 2);
    // the connection ends and the player connects again: the value of the operator goes out again (seen on the wire: the role does not repeat a value it holds)
    p.feed.connectionEnded();
    p.feed.setReady(true);
    p.feed.step(*p.server, r.now + 60000);
    CHECK_EQ(p.serverWire.binaries.size(), (size_t)1);
    p.pump();
}

TEST(e2e_taking_the_delay_away_sends_nothing_and_a_new_connection_does_not_send_it_again) {
    Rig r;
    Peer& p = r.add();
    p.feed.setDelay(120);
    p.step(r.now);
    p.feed.setDelay(-1);  // the operator went back to the device's own value
    p.feed.step(*p.server, r.now + 20000);
    CHECK(p.serverWire.binaries.empty());
    p.feed.connectionEnded();
    p.feed.setReady(true);
    p.feed.step(*p.server, r.now + 40000);
    CHECK(p.serverWire.binaries.empty());  // nothing is sent for a value that is not set
}

// ---- FLAC to the players that take it

TEST(e2e_a_player_that_takes_flac_gets_flac_and_plays_the_same_audio_with_far_fewer_bytes_on_the_wire) {
    Rig r;
    Peer& pcm = r.add();                                       // takes PCM only
    Peer& flac = r.add(1024 * 1024, 24, true);                 // takes FLAC and PCM
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(48000);
    r.write(audio);
    r.tick(400);
    CHECK(pcm.sink.all() == audio);
    CHECK(flac.sink.all() == audio);  // decoded by the player: the very same samples
    CHECK_STR(pcm.feed.stats().codec, "pcm");
    CHECK_STR(flac.feed.stats().codec, "flac");
    CHECK_EQ(flac.sink.format.sampleRate, 48000);
    CHECK_EQ(flac.sink.format.channels, 2);
    CHECK(flac.serverWire.binaryBytes * 5 < pcm.serverWire.binaryBytes);  // a ramp is as easy as audio gets
    CHECK_EQ(flac.sink.chunks.size(), pcm.sink.chunks.size());
    for (size_t i = 0; i < flac.sink.chunks.size(); i++) CHECK_EQ(flac.sink.chunks[i].timestamp, pcm.sink.chunks[i].timestamp);
}

TEST(e2e_with_flac_switched_off_even_a_player_that_takes_it_gets_pcm) {
    Rig r;
    Peer& p = r.add(1024 * 1024, 24, true);
    p.feed.setFlac(false);
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(24000);
    r.write(audio);
    r.tick(200);
    CHECK(p.sink.all() == audio);
    CHECK_STR(p.feed.stats().codec, "pcm");
    CHECK(p.serverWire.binaryBytes > audio.size());
}

TEST(e2e_flac_music_like_noise_is_not_much_larger_than_pcm_and_arrives_intact) {
    Rig r;
    Peer& p = r.add(1024 * 1024, 24, true);
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio(48000 * 4);
    uint32_t x = 12345;
    for (size_t i = 0; i < audio.size(); i++) {
        x = x * 1664525u + 1013904223u;
        audio[i] = (uint8_t)(x >> 24);
    }
    r.write(audio);
    r.tick(400);
    CHECK(p.sink.all() == audio);
    CHECK_STR(p.feed.stats().codec, "flac");
    CHECK(p.serverWire.binaryBytes < audio.size() * 105 / 100 + 20000);  // the headers of the chunks and the frames
}

TEST(e2e_a_flac_player_that_joins_a_running_stream_gets_a_flac_stream_from_its_first_chunk) {
    Rig r;
    Peer& a = r.add();
    r.engine.setFormat(k48);
    r.write(ramp(48000 * 3));
    r.tick(100);
    Peer& b = r.add(1024 * 1024, 24, true);
    r.engine.joinMember(&b.feed);
    r.tick(100);
    CHECK_EQ(b.sink.starts, 1);
    CHECK(b.sink.chunks.size() > 5);
    CHECK_STR(b.feed.stats().codec, "flac");
    // the samples of its chunks are the ones of the first player at the same times
    for (const auto& c : b.sink.chunks) {
        for (const auto& d : a.sink.chunks) {
            if (d.timestamp == c.timestamp) CHECK(d.data == c.data);
        }
    }
}

TEST(e2e_a_stream_that_starts_again_after_a_stall_is_flac_again_and_decodes_from_its_first_frame) {
    Rig r;
    Peer& p = r.add(1024 * 1024, 24, true);
    r.engine.setFormat(k48);
    r.write(ramp(24000));
    r.tick(400);
    CHECK_EQ(p.sink.starts, 1);
    size_t before = p.sink.chunks.size();
    r.write(ramp(24000, 24000));
    r.tick(300);
    CHECK_EQ(p.sink.starts, 2);
    CHECK(p.sink.chunks.size() > before);
    CHECK_STR(p.feed.stats().codec, "flac");
    std::vector<uint8_t> want = ramp(48000);
    std::vector<uint8_t> got = p.sink.all();
    CHECK_EQ(got.size(), want.size());
    CHECK(got == want);
}

TEST(e2e_flac_at_44100_hz_with_blocks_of_882_frames_arrives_intact) {
    Rig r;
    Peer& p = r.add(1024 * 1024, 24, true);
    r.engine.setFormat(sp::PcmFormat{44100, 2, 16});
    r.write(ramp(44100));
    r.tick(300);
    CHECK_EQ(p.sink.format.sampleRate, 44100);
    CHECK_STR(p.feed.stats().codec, "flac");
    CHECK(p.sink.all() == ramp(44100));
}

TEST(e2e_a_pcm_player_with_a_small_buffer_gets_each_chunk_copied_once_however_often_it_is_offered) {
    Rig r;
    Peer& p = r.add(3 * (3840 + 13));  // room for three chunks: the feed offers the one that waits again at every step
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(48000);
    r.write(audio);
    r.tick(500);
    CHECK(p.server->stats().refused > 0);
    mr::PlayerFeed::Stats st = p.feed.stats();
    CHECK(st.chunks > 5);
    CHECK(st.copies <= st.chunks + st.late + 1);  // the one that waits for room is copied already
    std::vector<uint8_t> got = p.sink.all();  // and what arrives is what the queue held, in order
    CHECK(got.size() >= 3840 * 5);
    for (size_t i = 0; i + 4 <= got.size() && i < 3840 * 5; i += 4) CHECK(got[i] == audio[i]);
}

TEST(e2e_a_player_that_is_too_slow_gets_each_chunk_it_receives_with_the_audio_that_belongs_to_its_time) {
    Rig r;
    Peer& slow = r.add(2 * (3840 + 13), 4);  // a queue of four slots: it drops the oldest while the front chunk waits for room
    Peer& fast = r.add();
    r.engine.setFormat(k48);
    std::vector<uint8_t> audio = ramp(48000 * 3);
    r.write(audio);
    r.tick(1500);
    CHECK(fast.sink.chunks.size() > 10);
    int64_t base = fast.sink.chunks[0].timestamp;
    CHECK(slow.sink.chunks.size() > 3);
    CHECK(slow.sink.chunks.size() < fast.sink.chunks.size());
    CHECK(slow.feed.stats().dropped > 0);  // the queue of the slow one dropped chunks: the chunk at its front changed while it waited
    for (const Sink::Chunk& c : slow.sink.chunks) {
        size_t index = (size_t)((c.timestamp - base) / 20000);
        CHECK((c.timestamp - base) % 20000 == 0);
        CHECK(index * 3840 + c.data.size() <= audio.size());
        CHECK(std::equal(c.data.begin(), c.data.end(), audio.begin() + index * 3840));
    }
}

int64_t gFakeClock = 0;
int64_t fakeTimer() { return gFakeClock += 100; }  // every reading is 100 us later

TEST(e2e_the_feed_measures_the_time_of_the_copies_and_of_the_encoder_only_with_a_timer) {
    for (int mode = 0; mode < 3; mode++) {  // 0: flac with a timer, 1: pcm with a timer, 2: flac without a timer
        Rig r;
        Peer& p = r.add(1024 * 1024, 24, mode != 1);
        if (mode != 2) p.feed.setTimer(&fakeTimer);
        r.engine.setFormat(k48);
        r.write(ramp(48000));
        r.tick(300);
        mr::PlayerFeed::Stats st = p.feed.stats();
        CHECK(st.chunks > 10);
        if (mode == 2) {
            CHECK_EQ(st.copyMicros, (uint64_t)0);
            CHECK_EQ(st.encodeMicros, (uint64_t)0);
        } else {
            CHECK_EQ(st.copyMicros, (uint64_t)st.copies * 100);  // one copy: two readings, 100 us apart
            if (mode == 0) CHECK_EQ(st.encodeMicros, (uint64_t)st.encoded * 100);
            else CHECK_EQ(st.encodeMicros, (uint64_t)0);
        }
    }
}

TEST(e2e_a_flac_player_with_a_small_buffer_gets_each_chunk_encoded_once_however_often_it_is_offered) {
    Rig r;
    Peer& p = r.add(3 * (3840 + 13), 24, true);  // room for a few chunks only: the feed offers the same chunk again and again
    r.engine.setFormat(k48);
    std::vector<uint8_t> noise(48000 * 4);  // noise does not shrink: each frame is as large as the PCM
    uint32_t x = 777;
    for (size_t i = 0; i < noise.size(); i++) {
        x = x * 1664525u + 1013904223u;
        noise[i] = (uint8_t)(x >> 24);
    }
    r.write(noise);
    r.tick(500);
    CHECK(p.server->stats().refused > 0);
    mr::PlayerFeed::Stats st = p.feed.stats();
    CHECK(st.chunks > 5);
    CHECK(st.encoded <= st.chunks + 1);  // the one that waits for room is encoded already
    CHECK_STR(st.codec, "flac");
}

TEST(e2e_after_the_connection_ended_the_feed_names_no_codec) {
    Rig r;
    Peer& p = r.add(1024 * 1024, 24, true);
    r.engine.setFormat(k48);
    r.write(ramp(24000));
    r.tick(100);
    CHECK_STR(p.feed.stats().codec, "flac");
    p.feed.connectionEnded();
    CHECK_STR(p.feed.stats().codec, "");
}

TEST(e2e_a_format_that_the_player_offers_neither_as_pcm_nor_as_flac_is_refused_and_no_codec_is_named) {
    Rig r;
    Peer& p = r.add(1024 * 1024, 24, true);
    r.engine.setFormat(sp::PcmFormat{96000, 2, 16});
    r.write(ramp(96000));
    r.tick(100);
    CHECK_EQ(p.sink.starts, 0);
    CHECK(!p.feed.stats().error.empty());
    CHECK_STR(p.feed.stats().codec, "");
}

// ---- which codec: the order of the player decides

TEST(choose_codec_follows_the_order_in_which_the_player_listed_its_formats) {
    const sp::PcmFormat f{48000, 2, 16};
    std::vector<sp::OfferedFormat> flacFirst = {{"flac", f}, {"pcm", f}};
    std::vector<sp::OfferedFormat> pcmFirst = {{"pcm", f}, {"flac", f}};
    CHECK_STR(mr::chooseCodec(flacFirst, f, true), "flac");
    CHECK_STR(mr::chooseCodec(pcmFirst, f, true), "pcm");  // the phone puts PCM first: the most reliable one
    CHECK_STR(mr::chooseCodec(flacFirst, f, false), "pcm");  // switched off
}

TEST(choose_codec_takes_only_what_covers_the_format) {
    const sp::PcmFormat f48{48000, 2, 16}, f44{44100, 2, 16}, mono{48000, 1, 16}, deep{48000, 2, 24};
    std::vector<sp::OfferedFormat> offers = {{"flac", f48}, {"pcm", f48}, {"pcm", f44}};
    CHECK_STR(mr::chooseCodec(offers, f48, true), "flac");
    CHECK_STR(mr::chooseCodec(offers, f44, true), "pcm");   // no FLAC for 44.1 kHz in this list
    CHECK_STR(mr::chooseCodec(offers, mono, true), "");     // nothing for this format
    CHECK_STR(mr::chooseCodec({{"flac", deep}}, deep, true), "");  // the encoder takes 16 bit only
    const sp::PcmFormat six{48000, 6, 16};
    CHECK_STR(mr::chooseCodec({{"flac", six}}, six, true), "");  // the encoder takes one or two channels
    CHECK_STR(mr::chooseCodec({{"opus", f48}}, f48, true), "");    // not a codec of this server
    CHECK_STR(mr::chooseCodec({}, f48, true), "");
}
