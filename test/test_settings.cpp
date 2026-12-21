#include "check.h"
#include "settings.h"

TEST(settings_have_the_defaults) {
    mr::Settings s;
    CHECK_EQ(s.deviceName, std::string("ESP Multiroom Server"));
    CHECK(s.webPassword.empty());
    CHECK(s.inputUrl.empty());
    CHECK(s.localOutput);
    CHECK_EQ(s.volume, 40);
    CHECK_EQ(s.output, std::string("headphone"));
}

TEST(settings_patch_changes_only_what_it_names) {
    mr::Settings s;
    sp::Json patch;
    sp::Json::parse("{\"volume\":70,\"muted\":true}", patch);
    std::string err;
    CHECK(s.apply(patch, &err));
    CHECK_EQ(s.volume, 70);
    CHECK(s.muted);
    CHECK_EQ(s.deviceName, std::string("ESP Multiroom Server"));
}

TEST(settings_a_wrong_member_changes_nothing) {
    mr::Settings s;
    sp::Json patch;
    sp::Json::parse("{\"volume\":70,\"output\":\"nowhere\"}", patch);
    std::string err;
    CHECK(!s.apply(patch, &err));
    CHECK(!err.empty());
    CHECK_EQ(s.volume, 40);
}

TEST(settings_input_url_is_checked) {
    mr::Settings s;
    sp::Json ok, https, junk;
    sp::Json::parse("{\"inputUrl\":\"http://radio.example.com:8000/live.mp3\"}", ok);
    sp::Json::parse("{\"inputUrl\":\"https://radio.example.com/live.mp3\"}", https);
    sp::Json::parse("{\"inputUrl\":\"rtsp://x/y\"}", junk);
    std::string err;
    CHECK(s.apply(ok, &err));
    CHECK_EQ(s.inputUrl, std::string("http://radio.example.com:8000/live.mp3"));
    CHECK(s.apply(https, &err));  // https is played too
    CHECK_EQ(s.inputUrl, std::string("https://radio.example.com/live.mp3"));
    CHECK(!s.apply(junk, &err));
    sp::Json empty;
    sp::Json::parse("{\"inputUrl\":\"\"}", empty);
    CHECK(s.apply(empty, &err));  // no input
    CHECK(s.inputUrl.empty());
}

TEST(settings_name_and_password_rules) {
    mr::Settings s;
    sp::Json a, b, c;
    sp::Json::parse("{\"deviceName\":\"\"}", a);
    sp::Json::parse("{\"deviceName\":\"Kitchen\",\"webPassword\":\"secret\"}", b);
    sp::Json::parse("{\"webPassword\":\"\"}", c);
    std::string err;
    CHECK(!s.apply(a, &err));  // a name is needed
    CHECK(s.apply(b, &err));
    CHECK_EQ(s.deviceName, std::string("Kitchen"));
    CHECK_EQ(s.webPassword, std::string("secret"));
    CHECK(s.apply(c, &err));
    CHECK(s.webPassword.empty());
}

TEST(settings_json_keeps_the_password_secret) {
    mr::Settings s;
    s.webPassword = "secret";
    CHECK(s.toJson(true).dump().find("secret") != std::string::npos);
    std::string open = s.toJson(false).dump();
    CHECK(open.find("secret") == std::string::npos);
    CHECK(open.find("\"hasPassword\":true") != std::string::npos);
}

TEST(settings_players_are_a_list_of_ids) {
    mr::Settings s;
    CHECK(s.players.empty());
    sp::Json a, b, c, d, e;
    sp::Json::parse("{\"players\":[\"kitchen\",\"living-room\"]}", a);
    sp::Json::parse("{\"players\":[\"a\",\"a\"]}", b);
    sp::Json::parse("{\"players\":[\"\"]}", c);
    sp::Json::parse("{\"players\":[1]}", d);
    sp::Json::parse("{\"players\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\"]}", e);
    std::string err;
    CHECK(s.apply(a, &err));
    CHECK_EQ(s.players.size(), (size_t)2);
    CHECK_EQ(s.players[1], std::string("living-room"));
    CHECK(!s.apply(b, &err));  // twice
    CHECK(!s.apply(c, &err));  // empty id
    CHECK(!s.apply(d, &err));  // not text
    CHECK(!s.apply(e, &err));  // more than 8
    CHECK_EQ(s.players.size(), (size_t)2);  // a wrong change leaves the old list
    CHECK(s.toJson(false).dump().find("\"players\":[\"kitchen\",\"living-room\"]") != std::string::npos);
}

TEST(settings_controller_access_is_on_by_default_and_can_be_switched) {
    mr::Settings s;
    CHECK(s.controller);
    sp::Json off, bad;
    sp::Json::parse("{\"controller\":false}", off);
    sp::Json::parse("{\"controller\":\"no\"}", bad);
    std::string err;
    CHECK(s.apply(off, &err));
    CHECK(!s.controller);
    CHECK(!s.apply(bad, &err));
    CHECK(s.toJson(false).dump().find("\"controller\":false") != std::string::npos);
}

TEST(settings_https_certificates_are_checked_unless_the_user_says_otherwise) {
    mr::Settings s;
    CHECK(!s.httpsInsecure);
    sp::Json on, bad;
    sp::Json::parse("{\"httpsInsecure\":true}", on);
    sp::Json::parse("{\"httpsInsecure\":1}", bad);
    std::string err;
    CHECK(s.apply(on, &err));
    CHECK(s.httpsInsecure);
    CHECK(!s.apply(bad, &err));
    CHECK(s.toJson(false).dump().find("\"httpsInsecure\":true") != std::string::npos);
}

TEST(settings_dlna_renderer_is_on_by_default_and_can_be_switched) {
    mr::Settings s;
    CHECK(s.dlna);
    sp::Json off, bad;
    sp::Json::parse("{\"dlna\":false}", off);
    sp::Json::parse("{\"dlna\":1}", bad);
    std::string err;
    CHECK(!s.apply(bad, &err));
    CHECK(s.dlna);
    CHECK(s.apply(off, &err));
    CHECK(!s.dlna);
    CHECK(s.toJson(false).dump().find("\"dlna\":false") != std::string::npos);
}

TEST(settings_player_delays_are_off_by_default_and_per_player) {
    mr::Settings s;
    CHECK(s.playerDelays.empty());
    sp::Json patch;
    sp::Json::parse("{\"playerDelays\":{\"kitchen\":120,\"bath\":0}}", patch);
    std::string err;
    CHECK(s.apply(patch, &err));
    CHECK_EQ(s.playerDelays.size(), (size_t)2);
    CHECK_EQ(s.playerDelays["kitchen"], 120);
    CHECK_EQ(s.playerDelays["bath"], 0);  // 0 is a value of the operator, not "none"
    sp::Json out = s.toJson(true);
    CHECK_EQ(out.get("playerDelays")->get("kitchen")->asInt(), (int64_t)120);
    mr::Settings back;
    CHECK(back.apply(out, &err));
    CHECK(back.playerDelays == s.playerDelays);
    // the whole map is replaced by a patch; an empty one takes all values away
    sp::Json clear;
    sp::Json::parse("{\"playerDelays\":{}}", clear);
    CHECK(s.apply(clear, &err));
    CHECK(s.playerDelays.empty());
}

TEST(settings_player_delays_are_checked) {
    const char* bad[] = {"{\"playerDelays\":[]}", "{\"playerDelays\":{\"a\":-1}}", "{\"playerDelays\":{\"a\":5001}}", "{\"playerDelays\":{\"a\":\"x\"}}",
                         "{\"playerDelays\":{\"\":10}}", "{\"playerDelays\":{\"a1\":1,\"a2\":1,\"a3\":1,\"a4\":1,\"a5\":1,\"a6\":1,\"a7\":1,\"a8\":1,\"a9\":1}}"};
    for (const char* b : bad) {
        mr::Settings s;
        sp::Json patch;
        sp::Json::parse(b, patch);
        std::string err;
        CHECK(!s.apply(patch, &err));
        CHECK(s.playerDelays.empty());
        CHECK(!err.empty());
    }
}

TEST(settings_autoplay_is_off_by_default) {
    mr::Settings s;
    CHECK(!s.autoplay);
    sp::Json patch;
    sp::Json::parse("{\"autoplay\":true}", patch);
    std::string err;
    CHECK(s.apply(patch, &err));
    CHECK(s.autoplay);
    CHECK(s.toJson(true).get("autoplay")->asBool());
    sp::Json bad;
    sp::Json::parse("{\"autoplay\":1}", bad);
    CHECK(!s.apply(bad, &err));
}

TEST(settings_autoplay_starts_once_on_the_network_of_the_user_when_there_is_an_address) {
    mr::Settings s;
    s.inputUrl = "http://radio.example.com/stream.mp3";
    CHECK(!mr::shouldAutoplay(s, true, false));  // off by default
    s.autoplay = true;
    CHECK(mr::shouldAutoplay(s, true, false));
    CHECK(!mr::shouldAutoplay(s, false, false));  // on the setup network of the device there is no radio
    CHECK(!mr::shouldAutoplay(s, true, true));    // only once per start: a stop by the user stays a stop
    s.inputUrl.clear();
    CHECK(!mr::shouldAutoplay(s, true, false));
}

TEST(settings_manual_players_are_validated_stored_and_follow_the_players) {
    mr::Settings s;
    sp::Json ok;
    sp::Json::parse("{\"players\":[\"a\",\"b\"],\"manualPlayers\":[{\"id\":\"a\",\"host\":\"10.0.0.2\",\"port\":8928,\"path\":\"/sendspin\",\"name\":\"A\"}]}", ok);
    std::string err;
    CHECK(s.apply(ok, &err));
    CHECK_EQ(s.manualPlayers.size(), (size_t)1);
    CHECK_STR(s.manualPlayers[0].host, "10.0.0.2");
    sp::Json out = s.toJson(true);
    CHECK_EQ(out.get("manualPlayers")->size(), (size_t)1);
    CHECK_STR(out.get("manualPlayers")->at(0).get("name")->asString(), "A");
    mr::Settings back;
    CHECK(back.apply(out, &err));
    CHECK_EQ(back.manualPlayers.size(), (size_t)1);
    CHECK_EQ(back.manualPlayers[0].port, 8928);
    // a player that leaves the group takes its address with it
    sp::Json drop;
    sp::Json::parse("{\"players\":[\"b\"]}", drop);
    CHECK(s.apply(drop, &err));
    CHECK(s.manualPlayers.empty());
}

TEST(settings_manual_players_wrong_members_change_nothing) {
    const char* bad[] = {
        "{\"manualPlayers\":{}}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"id\":\"a\",\"host\":\"\",\"port\":1}]}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"id\":\"a\",\"host\":\"h\",\"port\":0}]}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"id\":\"a\",\"host\":\"h\",\"port\":70000}]}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"id\":\"a\",\"host\":\"h\",\"port\":1,\"path\":\"sendspin\"}]}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"id\":\"\",\"host\":\"h\",\"port\":1}]}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"host\":\"h\",\"port\":1}]}",
        "{\"players\":[\"a\"],\"manualPlayers\":[{\"id\":\"a\",\"host\":\"h\",\"port\":1},{\"id\":\"a\",\"host\":\"i\",\"port\":1}]}",
    };
    for (const char* text : bad) {
        mr::Settings s;
        sp::Json patch;
        sp::Json::parse(text, patch);
        std::string err;
        if (s.apply(patch, &err)) printf("  accepted: %s\n", text);
        CHECK(!s.apply(patch, &err));
        CHECK(s.manualPlayers.empty());
    }
    mr::Settings many;
    std::string list = "[", ids = "[";
    for (int i = 0; i < 9; i++) {
        list += std::string(i ? "," : "") + "{\"id\":\"p" + std::to_string(i) + "\",\"host\":\"h\",\"port\":1}";
        ids += std::string(i ? "," : "") + "\"p" + std::to_string(i) + "\"";
    }
    sp::Json patch;
    sp::Json::parse("{\"players\":" + ids + "],\"manualPlayers\":" + list + "]}", patch);
    std::string err;
    CHECK(!many.apply(patch, &err));  // at most 8
}

TEST(settings_flac_is_on_by_default_and_a_switch_of_its_own) {
    mr::Settings s;
    CHECK(s.flac);
    CHECK(s.toJson(true).get("flac")->asBool());
    sp::Json patch;
    sp::Json::parse("{\"flac\":false}", patch);
    std::string err;
    CHECK(s.apply(patch, &err));
    CHECK(!s.flac);
    CHECK(!s.toJson(true).get("flac")->asBool());
    sp::Json bad;
    sp::Json::parse("{\"flac\":0}", bad);
    CHECK(!s.apply(bad, &err));
    CHECK(!err.empty());
    // what is stored comes back
    mr::Settings back;
    CHECK(back.apply(s.toJson(true), &err));
    CHECK(!back.flac);
}
