#include "check.h"
#include "now_playing.h"

TEST(now_playing_splits_artist_and_title_at_the_first_dash_with_spaces) {
    mr::NowPlaying n = mr::splitStreamTitle("Miles Davis - So What");
    CHECK_STR(n.artist, "Miles Davis");
    CHECK_STR(n.title, "So What");
    mr::NowPlaying m = mr::splitStreamTitle("A - B - C");
    CHECK_STR(m.artist, "A");
    CHECK_STR(m.title, "B - C");
}

TEST(now_playing_a_text_without_that_dash_is_a_title) {
    mr::NowPlaying n = mr::splitStreamTitle("Jay-Z");
    CHECK_STR(n.artist, "");
    CHECK_STR(n.title, "Jay-Z");
    CHECK_STR(mr::splitStreamTitle("News at 12").title, "News at 12");
}

TEST(now_playing_an_empty_side_is_not_a_split) {
    CHECK_STR(mr::splitStreamTitle(" - Title").title, "- Title");  // trimmed, nothing to split
    CHECK_STR(mr::splitStreamTitle(" - Title").artist, "");
    CHECK_STR(mr::splitStreamTitle("Artist - ").title, "Artist -");
    CHECK_STR(mr::splitStreamTitle("Artist - ").artist, "");
    CHECK_STR(mr::splitStreamTitle("").title, "");
    CHECK_STR(mr::splitStreamTitle("   ").title, "");
}

TEST(now_playing_trims_and_takes_the_en_dash) {
    mr::NowPlaying n = mr::splitStreamTitle("  Artist \xE2\x80\x93 Title  ");
    CHECK_STR(n.artist, "Artist");
    CHECK_STR(n.title, "Title");
}

namespace {
mr::NowPlayingInput playing() {
    mr::NowPlayingInput in;
    in.state = "playing";
    in.title = "Miles Davis - So What";
    in.streamTitle = true;
    in.station = "Jazz FM";
    in.positionSeconds = 12;
    return in;
}
}  // namespace

TEST(now_playing_metadata_of_a_station) {
    sp::TrackMetadata m = mr::trackMetadata(playing());
    CHECK_STR(m.title, "So What");
    CHECK_STR(m.artist, "Miles Davis");
    CHECK_STR(m.album, "Jazz FM");
    CHECK(m.hasProgress);
    CHECK_EQ(m.progressMs, (int64_t)12000);
    CHECK_EQ(m.durationMs, (int64_t)0);
    CHECK_EQ(m.speedMilli, 1000);
}

TEST(now_playing_the_title_of_a_control_point_is_not_split) {
    mr::NowPlayingInput in = playing();
    in.streamTitle = false;
    in.title = "Part 1 - The Beginning";
    sp::TrackMetadata m = mr::trackMetadata(in);
    CHECK_STR(m.title, "Part 1 - The Beginning");
    CHECK_STR(m.artist, "");
}

TEST(now_playing_paused_has_speed_zero) {
    mr::NowPlayingInput in = playing();
    in.paused = true;
    CHECK_EQ(mr::trackMetadata(in).speedMilli, 0);
}

TEST(now_playing_nothing_plays_nothing_is_shown) {
    for (const char* state : {"idle", "ended", "error", ""}) {
        mr::NowPlayingInput in = playing();
        in.state = state;
        sp::TrackMetadata m = mr::trackMetadata(in);
        CHECK(m == sp::TrackMetadata());
    }
}

TEST(now_playing_while_connecting_the_name_is_shown_without_a_position) {
    mr::NowPlayingInput in = playing();
    in.state = "connecting";
    sp::TrackMetadata m = mr::trackMetadata(in);
    CHECK_STR(m.title, "So What");
    CHECK(!m.hasProgress);
    in.state = "reconnecting";
    CHECK(!mr::trackMetadata(in).hasProgress);
}

TEST(now_playing_the_position_does_not_make_a_new_state) {
    mr::NowPlayingInput a = playing(), b = playing();
    b.positionSeconds = 13;
    CHECK(mr::trackMetadata(a) == mr::trackMetadata(b));
}
