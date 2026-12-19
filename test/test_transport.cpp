#include "check.h"
#include "transport.h"

namespace {
struct Out : mr::Transport::Output {
    std::vector<std::string> calls;
    bool playOk = true, resumeOk = true;
    bool play(const std::string& url, const std::string& title) override {
        calls.push_back("play " + url + " | " + title);
        return playOk;
    }
    void pause() override { calls.push_back("pause"); }
    bool resume() override {
        calls.push_back("resume");
        return resumeOk;
    }
    void stop() override { calls.push_back("stop"); }
};
const char kDidl[] =
    "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><item id=\"1\"><dc:title>Song</dc:title>"
    "<res protocolInfo=\"http-get:*:audio/mpeg:*\" duration=\"0:04:00\">http://h/a.mp3</res></item></DIDL-Lite>";
}  // namespace

TEST(transport_starts_without_media_and_refuses_play) {
    Out o;
    mr::Transport t(o);
    CHECK_EQ(std::string(t.stateName()), std::string("NO_MEDIA_PRESENT"));
    CHECK_EQ(t.play("1"), 701);
    CHECK_EQ(t.pause(), 701);
    CHECK(o.calls.empty());
    CHECK_EQ(t.actions(), std::string(""));
}

TEST(transport_set_uri_then_play_plays_the_address_with_the_title_of_the_metadata) {
    Out o;
    mr::Transport t(o);
    uint32_t v0 = t.version();
    CHECK_EQ(t.setUri("http://h/a.mp3", kDidl), 0);
    CHECK_EQ(std::string(t.stateName()), std::string("STOPPED"));
    CHECK_EQ(t.actions(), std::string("Play"));
    CHECK(t.version() != v0);
    CHECK_EQ(t.durationSeconds(), 240);
    CHECK_EQ(t.play("1"), 0);
    CHECK_EQ(std::string(t.stateName()), std::string("PLAYING"));
    CHECK_EQ(t.actions(), std::string("Pause,Stop"));
    CHECK_EQ(o.calls.size(), (size_t)1);
    CHECK_EQ(o.calls[0], std::string("play http://h/a.mp3 | Song"));
}

TEST(transport_without_a_title_the_last_part_of_the_address_names_the_track) {
    Out o;
    mr::Transport t(o);
    t.setUri("http://h/music/My%20Song.flac?x=1", "");
    t.play("");
    CHECK_EQ(o.calls[0], std::string("play http://h/music/My%20Song.flac?x=1 | My Song.flac"));
    CHECK_EQ(t.durationSeconds(), -1);
}

TEST(transport_pause_and_resume_keep_the_track) {
    Out o;
    mr::Transport t(o);
    t.setUri("http://h/a.mp3", kDidl);
    t.play("1");
    CHECK_EQ(t.pause(), 0);
    CHECK_EQ(std::string(t.stateName()), std::string("PAUSED_PLAYBACK"));
    CHECK_EQ(t.actions(), std::string("Play,Stop"));
    CHECK_EQ(t.play("1"), 0);
    CHECK_EQ(std::string(t.stateName()), std::string("PLAYING"));
    CHECK_EQ(o.calls.size(), (size_t)3);
    CHECK_EQ(o.calls[1], std::string("pause"));
    CHECK_EQ(o.calls[2], std::string("resume"));
    // a connection that is gone: the track starts again
    t.pause();
    o.resumeOk = false;
    CHECK_EQ(t.play("1"), 0);
    CHECK_EQ(o.calls.back(), std::string("play http://h/a.mp3 | Song"));
}

TEST(transport_stop_and_a_new_address) {
    Out o;
    mr::Transport t(o);
    t.setUri("http://h/a.mp3", kDidl);
    t.play("1");
    CHECK_EQ(t.stop(), 0);
    CHECK_EQ(std::string(t.stateName()), std::string("STOPPED"));
    CHECK_EQ(o.calls.back(), std::string("stop"));
    t.play("1");
    t.setUri("http://h/b.mp3", "");  // a new address while playing: the old one stops
    CHECK_EQ(o.calls.back(), std::string("stop"));
    CHECK_EQ(std::string(t.stateName()), std::string("STOPPED"));
    CHECK_EQ(t.uri(), std::string("http://h/b.mp3"));
}

TEST(transport_refuses_what_it_cannot_play) {
    Out o;
    mr::Transport t(o);
    CHECK_EQ(t.setUri("file:///x.mp3", ""), 716);
    CHECK_EQ(t.setUri("rtsp://h/x", ""), 716);
    CHECK_EQ(t.setUri("http://h/a.mp3", ""), 0);
    CHECK_EQ(t.play("2"), 717);  // another speed
    o.playOk = false;
    CHECK_EQ(t.play("1"), 501);
    CHECK_EQ(std::string(t.stateName()), std::string("STOPPED"));
    CHECK_EQ(t.setUri("", ""), 0);  // no address: no media
    CHECK_EQ(std::string(t.stateName()), std::string("NO_MEDIA_PRESENT"));
}

TEST(transport_seek_next_and_previous_are_not_available) {
    Out o;
    mr::Transport t(o);
    t.setUri("http://h/a.mp3", "");
    t.play("1");
    CHECK_EQ(t.seek(), 710);
    CHECK_EQ(t.next(), 701);
    CHECK_EQ(t.previous(), 701);
    CHECK_EQ(std::string(t.stateName()), std::string("PLAYING"));
}

TEST(transport_the_end_of_the_track_returns_to_stopped_and_an_error_says_so) {
    Out o;
    mr::Transport t(o);
    t.setUri("http://h/a.mp3", "");
    t.play("1");
    uint32_t v = t.version();
    t.onEnded();
    CHECK_EQ(std::string(t.stateName()), std::string("STOPPED"));
    CHECK(t.version() != v);
    CHECK_EQ(t.status(), std::string("OK"));
    v = t.version();
    t.onEnded();  // nothing is playing: nothing changes
    CHECK_EQ(t.version(), v);
    t.play("1");
    t.onError("the server answered 404");
    CHECK_EQ(std::string(t.stateName()), std::string("STOPPED"));
    CHECK_EQ(t.status(), std::string("ERROR_OCCURRED"));
    CHECK_EQ(t.play("1"), 0);
    CHECK_EQ(t.status(), std::string("OK"));
}

TEST(transport_the_state_for_the_event_names_everything_a_control_point_shows) {
    Out o;
    mr::Transport t(o);
    t.setUri("http://h/a.mp3", kDidl);
    t.play("1");
    mr::AvtState s = t.avtState();
    CHECK_EQ(s.transportState, std::string("PLAYING"));
    CHECK_EQ(s.uri, std::string("http://h/a.mp3"));
    CHECK_EQ(s.metadata, std::string(kDidl));
    CHECK_EQ(s.durationText, std::string("0:04:00"));
    CHECK_EQ(s.actions, std::string("Pause,Stop"));
}
