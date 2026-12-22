#include "check.h"
#include "renderer_control.h"
#include "upnp_events.h"

namespace {
struct Out : mr::Transport::Output {
    std::vector<std::string> calls;
    bool play(const std::string& url, const std::string& title) override { calls.push_back("play " + url); return true; }
    void pause() override { calls.push_back("pause"); }
    bool resume() override { calls.push_back("resume"); return true; }
    void stop() override { calls.push_back("stop"); }
};
struct Back : mr::RendererControl::Backend {
    int vol = 40;
    bool mute = false;
    int pos = 75;
    int volume() override { return vol; }
    void setVolume(int v) override { vol = v; }
    bool muted() override { return mute; }
    void setMuted(bool m) override { mute = m; }
    int positionSeconds() override { return pos; }
};
struct Rig {
    Out out;
    Back back;
    mr::Transport t{out};
    mr::RendererControl c{t, back};
    mr::RendererControl::Result call(const char* service, const char* action, std::map<std::string, std::string> args = {}) {
        if (!args.count("InstanceID")) args["InstanceID"] = "0";
        return c.call(std::string("urn:schemas-upnp-org:service:") + service + ":1", action, args);
    }
};
std::string get(const mr::RendererControl::Result& r, const char* name) {
    for (const auto& a : r.out) {
        if (a.first == name) return a.second;
    }
    return "<missing>";
}
const char kDidl[] = "<DIDL-Lite xmlns:dc=\"d\"><item><dc:title>Song</dc:title><res protocolInfo=\"http-get:*:audio/flac:*\" duration=\"0:04:00\">u</res></item></DIDL-Lite>";
}  // namespace

TEST(control_set_uri_play_and_the_state_that_comes_back) {
    Rig r;
    auto set = r.call("AVTransport", "SetAVTransportURI", {{"CurrentURI", "http://h/a.flac"}, {"CurrentURIMetaData", kDidl}});
    CHECK(set.ok);
    CHECK(r.call("AVTransport", "Play", {{"Speed", "1"}}).ok);
    CHECK_EQ(r.out.calls.back(), std::string("play http://h/a.flac"));
    auto info = r.call("AVTransport", "GetTransportInfo");
    CHECK(info.ok);
    CHECK_EQ(get(info, "CurrentTransportState"), std::string("PLAYING"));
    CHECK_EQ(get(info, "CurrentTransportStatus"), std::string("OK"));
    CHECK_EQ(get(info, "CurrentSpeed"), std::string("1"));
    auto pos = r.call("AVTransport", "GetPositionInfo");
    CHECK_EQ(get(pos, "Track"), std::string("1"));
    CHECK_EQ(get(pos, "TrackDuration"), std::string("0:04:00"));
    CHECK_EQ(get(pos, "RelTime"), std::string("0:01:15"));
    CHECK_EQ(get(pos, "AbsTime"), std::string("0:01:15"));
    CHECK_EQ(get(pos, "TrackURI"), std::string("http://h/a.flac"));
    CHECK_EQ(get(pos, "TrackMetaData"), std::string(kDidl));
    auto media = r.call("AVTransport", "GetMediaInfo");
    CHECK_EQ(get(media, "NrTracks"), std::string("1"));
    CHECK_EQ(get(media, "MediaDuration"), std::string("0:04:00"));
    CHECK_EQ(get(media, "CurrentURI"), std::string("http://h/a.flac"));
    CHECK_EQ(get(media, "PlayMedium"), std::string("NETWORK"));
    CHECK_EQ(get(r.call("AVTransport", "GetCurrentTransportActions"), "Actions"), std::string("Pause,Stop"));
}

TEST(control_no_media_shows_zero_tracks_and_a_position_of_zero) {
    Rig r;
    auto pos = r.call("AVTransport", "GetPositionInfo");
    CHECK_EQ(get(pos, "Track"), std::string("0"));
    CHECK_EQ(get(pos, "RelTime"), std::string("0:00:00"));
    CHECK_EQ(get(r.call("AVTransport", "GetMediaInfo"), "NrTracks"), std::string("0"));
    CHECK_EQ(get(r.call("AVTransport", "GetTransportInfo"), "CurrentTransportState"), std::string("NO_MEDIA_PRESENT"));
    CHECK_EQ(get(r.call("AVTransport", "GetTransportSettings"), "PlayMode"), std::string("NORMAL"));
    CHECK_EQ(get(r.call("AVTransport", "GetDeviceCapabilities"), "PlayMedia"), std::string("NETWORK"));
}

TEST(control_errors_carry_the_upnp_codes) {
    Rig r;
    auto play = r.call("AVTransport", "Play", {{"Speed", "1"}});
    CHECK(!play.ok);
    CHECK_EQ(play.code, 701);
    CHECK(!play.text.empty());
    CHECK_EQ(r.call("AVTransport", "Seek", {{"Unit", "REL_TIME"}, {"Target", "0:00:10"}}).code, 710);
    CHECK_EQ(r.call("AVTransport", "Next").code, 701);
    CHECK_EQ(r.call("AVTransport", "Previous").code, 701);
    CHECK_EQ(r.call("AVTransport", "SetAVTransportURI", {{"CurrentURI", "ftp://x"}, {"CurrentURIMetaData", ""}}).code, 716);
    CHECK_EQ(r.call("AVTransport", "NoSuchAction").code, 401);
    CHECK_EQ(r.call("AVTransport", "Play", {{"InstanceID", "3"}, {"Speed", "1"}}).code, 718);
    CHECK_EQ(r.call("RenderingControl", "GetVolume", {{"InstanceID", "3"}, {"Channel", "Master"}}).code, 702);
    CHECK_EQ(r.call("AVTransport", "SetAVTransportURI", {{"CurrentURIMetaData", ""}}).code, 402);  // no CurrentURI
    CHECK_EQ(r.call("NoSuchService", "Play").code, 401);
}

TEST(control_volume_and_mute_are_those_of_the_group) {
    Rig r;
    CHECK_EQ(get(r.call("RenderingControl", "GetVolume", {{"Channel", "Master"}}), "CurrentVolume"), std::string("40"));
    CHECK(r.call("RenderingControl", "SetVolume", {{"Channel", "Master"}, {"DesiredVolume", "65"}}).ok);
    CHECK_EQ(r.back.vol, 65);
    CHECK_EQ(r.call("RenderingControl", "SetVolume", {{"Channel", "Master"}, {"DesiredVolume", "101"}}).code, 601);
    CHECK_EQ(r.call("RenderingControl", "SetVolume", {{"Channel", "Master"}, {"DesiredVolume", "x"}}).code, 402);
    CHECK_EQ(r.call("RenderingControl", "SetVolume", {{"Channel", "Left"}, {"DesiredVolume", "5"}}).code, 402);  // only the master channel
    CHECK_EQ(r.back.vol, 65);
    CHECK(r.call("RenderingControl", "SetMute", {{"Channel", "Master"}, {"DesiredMute", "1"}}).ok);
    CHECK(r.back.mute);
    CHECK_EQ(get(r.call("RenderingControl", "GetMute", {{"Channel", "Master"}}), "CurrentMute"), std::string("1"));
    CHECK(r.call("RenderingControl", "SetMute", {{"Channel", "Master"}, {"DesiredMute", "false"}}).ok);
    CHECK(!r.back.mute);
    CHECK_EQ(get(r.call("RenderingControl", "ListPresets"), "CurrentPresetNameList"), std::string("FactoryDefaults"));
    CHECK(r.call("RenderingControl", "SelectPreset", {{"PresetName", "FactoryDefaults"}}).ok);
    CHECK_EQ(r.call("RenderingControl", "SelectPreset", {{"PresetName", "Other"}}).code, 701);
}

TEST(control_connection_manager) {
    Rig r;
    auto p = r.call("ConnectionManager", "GetProtocolInfo", {});
    CHECK(p.ok);
    CHECK_EQ(get(p, "Source"), std::string(""));
    CHECK_EQ(get(p, "Sink"), mr::sinkProtocolInfo());
    CHECK_EQ(get(r.call("ConnectionManager", "GetCurrentConnectionIDs", {}), "ConnectionIDs"), std::string("0"));
    auto i = r.call("ConnectionManager", "GetCurrentConnectionInfo", {{"ConnectionID", "0"}});
    CHECK(i.ok);
    CHECK_EQ(get(i, "Direction"), std::string("Input"));
    CHECK_EQ(get(i, "Status"), std::string("OK"));
    CHECK_EQ(get(i, "AVTransportID"), std::string("0"));
    CHECK_EQ(r.call("ConnectionManager", "GetCurrentConnectionInfo", {{"ConnectionID", "5"}}).code, 706);
}

// ---- the subscriptions of the events

TEST(events_a_callback_header_gives_the_http_address) {
    mr::Callback c;
    CHECK(mr::parseCallback("<http://192.168.1.20:49152/upnp/event/1>", c));
    CHECK_EQ(c.host, std::string("192.168.1.20"));
    CHECK_EQ(c.port, 49152);
    CHECK_EQ(c.path, std::string("/upnp/event/1"));
    CHECK(mr::parseCallback("<http://host/path><http://other/p>", c));  // the first one that is http is used
    CHECK_EQ(c.host, std::string("host"));
    CHECK_EQ(c.port, 80);
    CHECK(!mr::parseCallback("", c));
    CHECK(!mr::parseCallback("<https://x/y>", c));
    CHECK(!mr::parseCallback("http://x/y", c));
}

TEST(events_subscribe_renew_unsubscribe_and_expire) {
    mr::Subscriptions s;
    mr::Callback cb;
    mr::parseCallback("<http://10.0.0.2:80/e>", cb);
    std::string sid = s.add("AVTransport", cb, 1800, 1000);
    CHECK(sid.compare(0, 5, "uuid:") == 0);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)1);
    CHECK_EQ(s.list("RenderingControl").size(), (size_t)0);
    CHECK_EQ(s.nextSeq(sid), (uint32_t)0);
    CHECK_EQ(s.nextSeq(sid), (uint32_t)1);
    CHECK(s.renew(sid, 600, 2000));
    CHECK(!s.renew("uuid:unknown", 600, 2000));
    s.expire(2000 + 599);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)1);
    s.expire(2000 + 601);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)0);
    std::string a = s.add("AVTransport", cb, 1800, 0), b = s.add("AVTransport", cb, 1800, 0);
    CHECK(a != b);
    CHECK(s.remove(a));
    CHECK(!s.remove(a));
    CHECK_EQ(s.list("AVTransport").size(), (size_t)1);
}

TEST(events_a_subscriber_that_does_not_answer_is_dropped_after_three_failures) {
    mr::Subscriptions s;
    mr::Callback cb;
    mr::parseCallback("<http://10.0.0.2/e>", cb);
    std::string sid = s.add("AVTransport", cb, 1800, 0);
    s.failed(sid);
    s.failed(sid);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)1);
    s.delivered(sid);  // a good delivery starts the count again
    s.failed(sid);
    s.failed(sid);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)1);
    s.failed(sid);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)0);
}

TEST(events_the_number_of_subscribers_is_bounded) {
    mr::Subscriptions s;
    mr::Callback cb;
    mr::parseCallback("<http://10.0.0.2/e>", cb);
    for (int i = 0; i < 10; i++) s.add("AVTransport", cb, 1800, i);
    CHECK_EQ(s.list("AVTransport").size(), (size_t)4);  // the oldest are replaced
}

TEST(events_a_timeout_header_is_read) {
    CHECK_EQ(mr::parseTimeout("Second-300"), 300);
    CHECK_EQ(mr::parseTimeout("Second-infinite"), 1800);
    CHECK_EQ(mr::parseTimeout(""), 1800);
    CHECK_EQ(mr::parseTimeout("Second-99999"), 1800);  // capped at the default
    CHECK_EQ(mr::parseTimeout("Second-5"), 5);
}

TEST(renderer_log_skips_the_polls_that_worked_and_keeps_everything_else) {
    // the control points ask for the position and the volume every few seconds: those lines pushed the useful ones out of the short log
    CHECK(mr::quietDlnaAction("GetPositionInfo", true));
    CHECK(mr::quietDlnaAction("GetTransportInfo", true));
    CHECK(mr::quietDlnaAction("GetVolume", true));
    CHECK(mr::quietDlnaAction("GetMute", true));
    CHECK(!mr::quietDlnaAction("GetPositionInfo", false));  // a poll that failed is worth a line
    CHECK(!mr::quietDlnaAction("Play", true));
    CHECK(!mr::quietDlnaAction("SetAVTransportURI", true));
    CHECK(!mr::quietDlnaAction("Stop", true));
    CHECK(!mr::quietDlnaAction("SetVolume", true));
    CHECK(!mr::quietDlnaAction("", true));
}
