// The visualizer role end to end on the computer: the ring, the stream engine with the tap, the analysis, the frames of a display's connection, a server session that
// serves the role, and the real client role of the visualizer firmware on the other end of a simulated wire.
#include <cmath>

#include "byte_ring.h"
#include "check.h"
#include "stream_engine.h"
#include "viz_rig.h"
#include "viz_tap.h"

namespace {

struct NoLock : mr::FeedLock {
    void lock() override {}
    void unlock() override {}
};

struct HeapMemory : mr::VizMemory {
    std::vector<std::vector<float>> blocks;
    void* get(size_t bytes) override {
        blocks.emplace_back(bytes / 4 + 4);
        return blocks.back().data();
    }
};

const sp::PcmFormat k48{48000, 2, 16};

/// Audio of a sine of 1 kHz at {@code amp}, {@code frames} sample frames from the sample {@code from}.
std::vector<uint8_t> sineAudio(size_t frames, size_t from, double amp = 0.5, double hz = 1000) {
    std::vector<uint8_t> pcm(frames * 4);
    for (size_t i = 0; i < frames; i++) {
        int16_t v = (int16_t)lrint(amp * 32767.0 * sin(2 * M_PI * hz * (double)(from + i) / 48000.0));
        memcpy(&pcm[i * 4], &v, 2);
        memcpy(&pcm[i * 4 + 2], &v, 2);
    }
    return pcm;
}

/// One group: the engine with the tap, and displays with their connections.
struct Group {
    int64_t now = 10000000;
    mr::ByteRing ring{1 << 20};
    mr::StreamEngine engine{ring, mr::StreamEngine::Config()};
    NoLock lock;
    HeapMemory memory;
    mr::VizTap tap{lock, memory};
    struct Display {
        std::unique_ptr<vtst::VizPeer> peer;
        sp::VizFeed feed;
    };
    std::vector<std::unique_ptr<Display>> displays;

    Group() { engine.addMember(&tap); }

    Display& addDisplay(const sp::VizRequest& request, uint32_t capacity = 24 * 1024) {
        displays.emplace_back(new Display());
        Display& d = *displays.back();
        d.peer.reset(new vtst::VizPeer(&now, request, capacity));
        tap.add(&d.feed);
        return d;
    }

    /// The time moves by 5 ms: the engine cuts, the connections work.
    void tick(int count = 1) {
        for (int i = 0; i < count; i++) {
            now += 5000;
            engine.tick(now);
            for (auto& d : displays) {
                sp::SessionVizOut out(*d->peer->server);
                d->feed.pump(out, tap.playing());
                d->peer->step();
            }
        }
    }
    void write(const std::vector<uint8_t>& pcm) { ring.write(pcm.data(), pcm.size()); }
};

sp::VizRequest asked(bool loud = true, bool spec = true, bool peak = false, bool fpeak = true, int rate = 30, int bins = 16) {
    sp::VizRequest r;
    r.loudness = loud;
    r.spectrum = spec;
    r.peak = peak;
    r.fPeak = fpeak;
    r.rateMax = rate;
    r.bins = bins;
    r.scale = "mel";
    r.fMin = 40;
    r.fMax = 16000;
    return r;
}

}  // namespace

TEST(e2eviz_a_display_shows_the_music_of_the_group_and_goes_quiet_when_it_stops) {
    Group g;
    Group::Display& d = g.addDisplay(asked());
    for (int i = 0; i < 80; i++) g.tick();  // the clock of the display settles
    g.engine.setFormat(k48);
    g.write(sineAudio(48000 * 2, 0));  // two seconds of 1 kHz
    CHECK(!d.peer->role->visualizing());
    g.tick(400);  // the engine starts, leads, and the frames reach the display
    CHECK(d.peer->role->visualizing());
    sp::VizView v = d.peer->role->view();
    CHECK(v.loudness > 0);
    CHECK(fabs(sp::VizAnalyzer::dbOfLevel(v.loudness) - (-9.0)) < 1.0);  // a sine of 0.5 full scale
    CHECK(abs(v.fPeakHz - 1000) <= 8);
    CHECK_EQ(v.spectrum.size(), (size_t)16);
    CHECK(d.feed.sent() > 20);
    CHECK_EQ(d.feed.dropped(), (uint32_t)0);
    g.engine.stop();
    g.tick(20);
    CHECK(!d.peer->role->visualizing());
    CHECK(!d.peer->server->visualizerStreaming());
}

TEST(e2eviz_the_stream_of_the_display_follows_the_group_when_it_plays_again) {
    Group g;
    Group::Display& d = g.addDisplay(asked());
    for (int i = 0; i < 80; i++) g.tick();
    g.engine.setFormat(k48);
    g.write(sineAudio(48000, 0));
    g.tick(150);
    CHECK(d.peer->role->visualizing());
    g.engine.stop();
    g.tick(10);
    CHECK(!d.peer->role->visualizing());
    g.engine.setFormat(k48);
    g.write(sineAudio(48000, 0));
    g.tick(150);
    CHECK(d.peer->role->visualizing());
}

TEST(e2eviz_a_display_that_connects_while_the_music_plays_starts_at_once) {
    Group g;
    g.engine.setFormat(k48);
    g.write(sineAudio(48000 * 3, 0));
    g.tick(100);  // the stream runs
    CHECK(g.tap.playing());
    Group::Display& d = g.addDisplay(asked());
    for (int i = 0; i < 100; i++) g.tick();
    CHECK(d.peer->role->visualizing());
    CHECK(d.feed.sent() > 0);
}

TEST(e2eviz_two_displays_and_a_player_in_one_group_each_get_theirs) {
    Group g;
    Group::Display& a = g.addDisplay(asked(true, false, false, true, 25));
    Group::Display& b = g.addDisplay(asked(true, true, false, false, 10, 8));
    for (int i = 0; i < 80; i++) g.tick();
    g.engine.setFormat(k48);
    g.write(sineAudio(48000 * 2, 0, 0.5, 440));
    g.tick(400);
    CHECK(a.peer->role->visualizing() && b.peer->role->visualizing());
    CHECK(abs(a.peer->role->view().fPeakHz - 440) <= 8);
    CHECK_EQ(a.peer->role->view().spectrum.size(), (size_t)0);  // it did not ask for a spectrum
    CHECK_EQ(b.peer->role->view().spectrum.size(), (size_t)8);
    CHECK_EQ(b.peer->role->view().fPeakHz, -1);
    CHECK(a.feed.sent() > b.feed.sent());  // 25 frames a second against 10
}

TEST(e2eviz_a_display_that_goes_away_is_not_analysed_for_any_more) {
    Group g;
    Group::Display& d = g.addDisplay(asked());
    for (int i = 0; i < 80; i++) g.tick();
    g.engine.setFormat(k48);
    g.write(sineAudio(48000 * 3, 0));
    g.tick(200);
    CHECK(g.tap.analysed() > 10);
    g.tap.remove(&d.feed);
    d.feed.reset();
    uint32_t before = g.tap.analysed();
    g.tick(100);
    CHECK_EQ(g.tap.analysed(), before);  // nobody wants frames: the audio goes by
}

TEST(e2eviz_the_display_with_a_small_buffer_gets_frames_as_room_comes_and_none_late) {
    Group g;
    Group::Display& d = g.addDisplay(asked(true, true, false, true, 50, 16), 600);  // room for a few frames only
    for (int i = 0; i < 80; i++) g.tick();
    g.engine.setFormat(k48);
    g.write(sineAudio(48000 * 4, 0));
    g.tick(500);
    CHECK(d.peer->role->visualizing());
    CHECK(d.feed.sent() > 10);
    CHECK(d.feed.dropped() > 0);  // the buffer was full now and then
    CHECK(d.peer->server->visualizerOutstandingBytes() <= 600);
}
