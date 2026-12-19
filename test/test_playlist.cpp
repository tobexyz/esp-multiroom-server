#include "check.h"
#include "input.h"
#include "playlist.h"

TEST(m3u_gives_its_addresses_and_skips_comments) {
    mr::PlaylistResult r = mr::parsePlaylist("#EXTM3U\r\n#EXTINF:-1,NDR 1\r\nhttp://icecast.ndr.de/ndr/ndr1niedersachsen/hannover/mp3/128/stream.mp3\r\n\r\nhttp://second.example/s\r\n");
    CHECK(!r.hls);
    CHECK_EQ(r.urls.size(), (size_t)2);
    CHECK_EQ(r.urls[0], std::string("http://icecast.ndr.de/ndr/ndr1niedersachsen/hannover/mp3/128/stream.mp3"));
    CHECK_EQ(r.urls[1], std::string("http://second.example/s"));
}

TEST(m3u_without_a_header_and_with_a_bom_and_blanks) {
    mr::PlaylistResult r = mr::parsePlaylist("\xEF\xBB\xBF  http://a.example/stream  \n/relative/path.mp3\n");
    CHECK_EQ(r.urls.size(), (size_t)2);
    CHECK_EQ(r.urls[0], std::string("http://a.example/stream"));
    CHECK_EQ(r.urls[1], std::string("/relative/path.mp3"));
}

TEST(pls_gives_its_files_in_the_order_of_their_numbers) {
    mr::PlaylistResult r = mr::parsePlaylist("[playlist]\r\nNumberOfEntries=2\r\nFile2=http://b.example/two\r\nTitle2=Two\r\nFile1=http://a.example/one\r\nTitle1=One\r\nVersion=2\r\n");
    CHECK(!r.hls);
    CHECK_EQ(r.urls.size(), (size_t)2);
    CHECK_EQ(r.urls[0], std::string("http://a.example/one"));
    CHECK_EQ(r.urls[1], std::string("http://b.example/two"));
}

TEST(hls_is_told_apart) {
    mr::PlaylistResult r = mr::parsePlaylist("#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:10\n#EXTINF:10,\nseg1.ts\n#EXTINF:10,\nseg2.ts\n");
    CHECK(r.hls);
}

TEST(a_playlist_that_is_junk_or_too_big_is_limited) {
    CHECK(mr::parsePlaylist("").urls.empty());
    CHECK(mr::parsePlaylist("#EXTM3U\n#only comments\n").urls.empty());
    std::string many;
    for (int i = 0; i < 100; i++) many += "http://a.example/" + std::to_string(i) + "\n";
    CHECK(mr::parsePlaylist(many).urls.size() <= 32);
    std::string longLine = "http://a.example/" + std::string(1000, 'x') + "\n";
    CHECK(mr::parsePlaylist(longLine).urls.empty());  // an address that long is none
}

TEST(input_collects_a_playlist_instead_of_playing_it) {
    for (const char* type : {"audio/x-mpegurl", "audio/mpegurl", "application/x-mpegurl", "audio/x-scpls", "application/pls+xml"}) {
        mr::InputPipeline p;
        std::string audio;
        p.setSink([&](const uint8_t* d, size_t n) { audio.append((const char*)d, n); });
        std::string wire = std::string("HTTP/1.1 200 OK\r\nContent-Type: ") + type + "\r\n\r\n#EXTM3U\nhttp://a.example/stream\n";
        p.feed((const uint8_t*)wire.data(), wire.size());
        CHECK(p.ok());
        CHECK(p.isPlaylist());
        CHECK(audio.empty());
        mr::PlaylistResult r = p.playlist();
        CHECK_EQ(r.urls.size(), (size_t)1);
        CHECK_EQ(r.urls[0], std::string("http://a.example/stream"));
    }
}

TEST(input_recognises_a_playlist_by_its_start_or_by_the_name_of_the_file) {
    {
        mr::InputPipeline p;
        std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n[playlist]\nFile1=http://a.example/s\n";
        p.feed((const uint8_t*)wire.data(), wire.size());
        CHECK(p.ok() && p.isPlaylist());
        CHECK_EQ(p.playlist().urls.size(), (size_t)1);
    }
    {
        mr::InputPipeline::Config cfg;
        cfg.pathHint = "/radio/stream.m3u";
        mr::InputPipeline p(cfg);
        std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\n\r\nhttp://a.example/s\n";
        p.feed((const uint8_t*)wire.data(), wire.size());
        CHECK(p.ok() && p.isPlaylist());
        CHECK_EQ(p.playlist().urls.size(), (size_t)1);
    }
}

TEST(input_says_that_hls_is_not_supported) {
    mr::InputPipeline p;
    std::string wire = "HTTP/1.1 200 OK\r\nContent-Type: application/vnd.apple.mpegurl\r\n\r\n#EXTM3U\n#EXT-X-VERSION:3\n#EXTINF:10,\nseg1.ts\n";
    p.feed((const uint8_t*)wire.data(), wire.size());
    CHECK(p.isPlaylist());
    CHECK(p.playlist().hls);
}
