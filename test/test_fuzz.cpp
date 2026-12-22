// Fuzz tests of what the network reaches on the server: the HTTP head and the chunked body of a radio stream, the ICY metadata, WAV, MP3 and FLAC streams, the playlists, the
// SOAP, SSDP and DIDL of the DLNA renderer (any host on the network can send those), the settings patches of the web API and the commands of a group manager.
// Seeded rounds (a failure prints its seed); best in a build with sanitizers (cmake -DSANITIZE=ON) and with FUZZ_ROUNDS=50 or more. Where the right answer is known (a valid
// stream, damaged only in how it is cut into pieces) the test checks it, otherwise that nothing crashes or hangs and that the limits hold.
#include <fstream>
#include <sstream>

#include "check.h"
#include "didl.h"
#include "fuzz.h"
#include "group_manager.h"
#include "http.h"
#include "icy.h"
#include "aac_decoder.h"
#include "input.h"
#include "playlist.h"
#include "settings.h"
#include "soap.h"
#include "ssdp.h"
#include "upnp_events.h"
#include "wav.h"

using fz::Rng;

namespace {

std::vector<uint8_t> readFixture(const char* name) {
    std::ifstream in(std::string(FIXTURE_DIR) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    return std::vector<uint8_t>(s.begin(), s.end());
}

std::vector<uint8_t> bytesOf(const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); }

/// {@code data} in pieces of random sizes to {@code f(piece, size)}.
template <class F>
void inPieces(Rng& r, const std::vector<uint8_t>& data, F f) {
    size_t pos = 0;
    while (pos < data.size()) {
        size_t n = 1 + r.below(r.chance(50) ? 9 : 2500);
        if (pos + n > data.size()) n = data.size() - pos;
        f(data.data() + pos, n);
        pos += n;
    }
}

}  // namespace

// ---- HTTP

TEST(fuzz_http_the_head_parser_takes_any_bytes_and_a_valid_head_in_any_pieces_gives_the_same_head) {
    for (int seed = 1; seed <= fz::rounds(400); seed++) {
        Rng r(seed);
        std::string head = "HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\nicy-metaint: 8192\r\nTransfer-Encoding: chunked\r\nicy-name: Radio\r\n\r\nBODY";
        // valid, only cut into pieces: always the same head, and the body starts where the head ends
        {
            mr::HttpHeadParser p;
            std::vector<uint8_t> all = bytesOf(head);
            size_t consumed = 0;
            inPieces(r, all, [&](const uint8_t* d, size_t n) {
                if (!p.done()) consumed += p.feed(d, n);
            });
            CHECK(p.done() && !p.failed());
            CHECK_EQ(p.head().status, 200);
            CHECK_EQ(p.head().icyMetaint(), (size_t)8192);
            CHECK(p.head().chunked());
            CHECK_EQ(consumed, head.size() - 4);
        }
        // damaged
        std::vector<uint8_t> bad = r.chance(80) ? fz::mutate(r, bytesOf(head)) : fz::randomBytes(r, r.below(3000));
        mr::HttpHeadParser p;
        size_t used = 0;
        inPieces(r, bad, [&](const uint8_t* d, size_t n) {
            if (!p.done() && !p.failed()) {
                size_t u = p.feed(d, n);
                CHECK(u <= n);
                used += u;
            }
        });
        CHECK(used <= bad.size());
        if (p.done()) {
            (void)p.head().contentLength();
            (void)p.head().icyMetaint();
            (void)p.head().location();
            (void)p.head().redirect();
        }
    }
}

TEST(fuzz_http_a_chunked_body_gives_the_data_back_however_it_is_cut_and_damage_never_crashes) {
    for (int seed = 1; seed <= fz::rounds(400); seed++) {
        Rng r(seed);
        std::vector<uint8_t> data = fz::randomBytes(r, r.below(6000));
        std::string wire;
        size_t pos = 0;
        while (pos < data.size()) {
            size_t n = 1 + r.below(900);
            if (pos + n > data.size()) n = data.size() - pos;
            char hex[16];
            snprintf(hex, sizeof(hex), r.chance(20) ? "%X;ext=1" : "%x", (unsigned)n);
            wire += hex;
            wire += "\r\n";
            wire.append((const char*)data.data() + pos, n);
            wire += "\r\n";
            pos += n;
        }
        wire += "0\r\n";
        if (r.chance(50)) wire += "X-Trailer: a\r\n";
        wire += "\r\n";
        {
            mr::ChunkedDecoder d;
            std::vector<uint8_t> out;
            inPieces(r, bytesOf(wire), [&](const uint8_t* p, size_t n) { d.feed(p, n, [&](const uint8_t* b, size_t m) { out.insert(out.end(), b, b + m); }); });
            CHECK(d.finished() && !d.failed());
            CHECK(out == data);
        }
        mr::ChunkedDecoder d;
        size_t total = 0;
        std::vector<uint8_t> bad = r.chance(85) ? fz::mutate(r, bytesOf(wire)) : fz::randomBytes(r, r.below(500));
        inPieces(r, bad, [&](const uint8_t* p, size_t n) { d.feed(p, n, [&](const uint8_t*, size_t m) { total += m; }); });
        CHECK(total <= bad.size());
    }
}

TEST(fuzz_http_an_address_is_read_or_refused_within_its_limits) {
    static const std::vector<std::string> pieces = {"http://", "https://", "ftp://", "", "host", "a.b.c", "[::1]", ":", ":80", ":0", ":65536", ":99999999999", "/", "/path", "?q=1", "#f",
                                                     "@", " ", "\r\n", "\xff", "%00", "x"};
    for (int seed = 1; seed <= fz::rounds(2000); seed++) {
        Rng r(seed);
        std::string text;
        int n = r.range(0, 6);
        for (int i = 0; i < n; i++) text += r.chance(90) ? r.pick(pieces) : fz::randomString(r);
        mr::Url u;
        std::string why;
        if (u.parse(text, &why)) {
            CHECK(!u.host.empty());
            CHECK(u.port >= 1 && u.port <= 65535);
            CHECK(!u.path.empty() && u.path[0] == '/');
            (void)u.origin();
            std::string ref = fz::randomString(r) + (r.chance(50) ? "/x" : "");
            (void)u.resolve(r.chance(30) ? "//" + ref : r.chance(50) ? "/" + ref : ref);
        } else {
            CHECK(!why.empty());
        }
    }
}

// ---- the audio streams

TEST(fuzz_icy_the_audio_comes_out_unchanged_whatever_the_pieces_and_damage_never_crashes) {
    for (int seed = 1; seed <= fz::rounds(300); seed++) {
        Rng r(seed);
        size_t metaint = r.chance(10) ? 0 : (size_t)r.range(1, 3000);
        std::vector<uint8_t> audio = fz::randomBytes(r, r.below(20000));
        std::vector<uint8_t> wire;
        size_t pos = 0;
        while (pos < audio.size()) {
            size_t n = metaint == 0 ? audio.size() - pos : std::min(metaint, audio.size() - pos);
            wire.insert(wire.end(), audio.begin() + pos, audio.begin() + pos + n);
            pos += n;
            if (metaint != 0 && n == metaint) {
                std::string title = "StreamTitle='" + fz::randomString(r) + "';";
                size_t blocks = (title.size() + 15) / 16;
                if (blocks > 255) blocks = 0, title.clear();
                wire.push_back((uint8_t)blocks);
                title.resize(blocks * 16, 0);
                wire.insert(wire.end(), title.begin(), title.end());
            }
        }
        {
            mr::IcyDemux d(metaint);
            std::vector<uint8_t> out;
            inPieces(r, wire, [&](const uint8_t* p, size_t n) { d.feed(p, n, [&](const uint8_t* b, size_t m) { out.insert(out.end(), b, b + m); }); });
            if (out != audio) printf("  seed %d: metaint %zu, %zu of %zu bytes of audio\n", seed, metaint, out.size(), audio.size());
            CHECK(out == audio);
        }
        mr::IcyDemux d(r.chance(80) ? metaint : (size_t)r.range(0, 5000));
        size_t total = 0;
        std::vector<uint8_t> bad = r.chance(80) ? fz::mutate(r, wire) : fz::randomBytes(r, r.below(3000));
        inPieces(r, bad, [&](const uint8_t* p, size_t n) { d.feed(p, n, [&](const uint8_t*, size_t m) { total += m; }); });
        CHECK(total <= bad.size());
        CHECK(d.title().size() <= 200);
    }
    for (int seed = 1; seed <= fz::rounds(500); seed++) {
        Rng r(seed);
        std::string block = "StreamTitle='" + fz::randomString(r) + "';StreamUrl='" + fz::randomString(r) + "';";
        if (r.chance(50)) block = std::string((const char*)fz::randomBytes(r, r.below(300)).data(), r.below(1));  // not a block
        CHECK(mr::IcyDemux::titleOf(block).size() <= 200);
    }
}

TEST(fuzz_wav_the_header_parser_takes_damaged_headers_and_a_valid_one_in_any_pieces) {
    std::vector<uint8_t> valid = {'R', 'I', 'F', 'F', 0xFF, 0xFF, 0xFF, 0xFF, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0, 0x44, 0xAC, 0, 0, 0x10, 0xB1, 2, 0, 4, 0, 16, 0,
                                  'd', 'a', 't', 'a', 0, 0, 0, 0, 1, 2, 3, 4};
    for (int seed = 1; seed <= fz::rounds(800); seed++) {
        Rng r(seed);
        {
            mr::WavHeaderParser p;
            size_t used = 0;
            inPieces(r, valid, [&](const uint8_t* d, size_t n) {
                if (!p.done()) used += p.feed(d, n);
            });
            CHECK(p.done() && !p.failed());
            CHECK_EQ(p.info().sampleRate, 44100);
            CHECK_EQ(used, valid.size() - 4);
        }
        mr::WavHeaderParser p;
        std::vector<uint8_t> bad = r.chance(85) ? fz::mutate(r, valid) : fz::randomBytes(r, r.below(300));
        size_t used = 0;
        inPieces(r, bad, [&](const uint8_t* d, size_t n) {
            if (!p.done() && !p.failed()) {
                size_t u = p.feed(d, n);
                CHECK(u <= n);
                used += u;
            }
        });
        CHECK(used <= bad.size());
    }
}

TEST(fuzz_input_a_radio_stream_of_any_kind_damaged_and_cut_anywhere_never_crashes_the_pipeline) {
    static const char* files[] = {"tone_44100_stereo.mp3", "tone_44100_stereo_id3.mp3", "tone_22050_mono.mp3", "tone_44100_stereo.flac", "tone_48000_mono.flac", "tone_44100_24bit.flac",
                                  "tone_44100_stereo.aac", "tone_48000_mono.aac", "tone_48000_51.aac", "tone_22050_stereo.aac", "tone_48000_71.aac"};
    static const char* types[] = {"audio/mpeg", "audio/flac", "audio/x-wav", "audio/aacp", "audio/x-scpls", "application/vnd.apple.mpegurl", "", "text/html"};
    std::vector<std::vector<uint8_t>> audio;
    for (const char* f : files) audio.push_back(readFixture(f));
    for (const auto& a : audio) CHECK(!a.empty());
    for (int seed = 1; seed <= fz::rounds(200); seed++) {
        Rng r(seed);
        std::string head = "HTTP/1.0 200 OK\r\nContent-Type: " + std::string(types[r.below(8)]) + "\r\n" + (r.chance(30) ? "icy-metaint: 4096\r\n" : "") +
                           (r.chance(20) ? "Transfer-Encoding: chunked\r\n" : "") + "\r\n";
        std::vector<uint8_t> wire = bytesOf(head);
        const std::vector<uint8_t>& body = audio[r.below((uint32_t)audio.size())];
        wire.insert(wire.end(), body.begin(), body.end());
        if (r.chance(10)) {
            std::string pls = "[playlist]\nFile1=http://x.example/a\n";
            wire.insert(wire.end(), pls.begin(), pls.end());
        }
        if (r.chance(85)) wire = fz::mutate(r, wire);
        mr::InputPipeline::Config cfg;
        cfg.format = r.chance(80) ? "auto" : (r.chance(50) ? "wav" : "pcm");
        cfg.rate = r.chance(50) ? 44100 : 48000;
        mr::InputPipeline pipe(cfg);
        size_t out = 0;
        pipe.setSink([&](const uint8_t*, size_t n) { out += n; });
        inPieces(r, wire, [&](const uint8_t* d, size_t n) {
            if (pipe.ok()) pipe.feed(d, n);
        });
        pipe.finish();
        (void)pipe.playlist();
        CHECK(out < wire.size() * 4000);  // a decoder cannot make more than a few thousand times the bytes it was given
    }
}

TEST(fuzz_aac_a_stream_damaged_cut_and_mixed_with_junk_never_crashes_the_decoder_and_its_buffer_stays_small) {
    static const char* files[] = {"tone_44100_stereo.aac", "tone_48000_mono.aac", "tone_48000_51.aac", "tone_22050_stereo.aac", "tone_48000_71.aac"};
    std::vector<std::vector<uint8_t>> audio;
    for (const char* f : files) audio.push_back(readFixture(f));
    for (const auto& a : audio) CHECK(!a.empty());
    for (int seed = 1; seed <= fz::rounds(150); seed++) {
        Rng r(seed);
        std::vector<uint8_t> wire;
        int parts = r.range(1, 3);
        for (int i = 0; i < parts; i++) {
            if (r.chance(30)) {
                std::vector<uint8_t> junk = fz::randomBytes(r, r.below(3000));
                wire.insert(wire.end(), junk.begin(), junk.end());
            }
            const std::vector<uint8_t>& a = audio[r.below((uint32_t)audio.size())];
            wire.insert(wire.end(), a.begin(), a.end());
        }
        if (r.chance(85)) wire = fz::mutate(r, wire);
        mr::AacDecoder d;
        size_t out = 0;
        inPieces(r, wire, [&](const uint8_t* p, size_t n) {
            d.feed(p, n, [&](const uint8_t*, size_t m) { out += m; });
            CHECK(d.bufferedBytes() <= 16 * 1024 + 2048);
        });
        CHECK(out <= wire.size() * 40);  // a frame of 1024 samples (4 KB) is at least 10 bytes of stream, with SBR 8 KB
    }
}

TEST(fuzz_playlist_any_text_gives_at_most_32_short_addresses) {
    static const std::vector<std::string> lines = {"#EXTM3U", "#EXTINF:-1,x", "#EXT-X-VERSION:3", "#EXT-X-TARGETDURATION:10", "http://a.example/s.mp3", "https://b.example:8000/x", "[playlist]",
                                                    "File1=http://c.example/s", "File2=", "NumberOfEntries=2", "Version=2", "Title1=x", "", " ", "\t", "ftp://x"};
    for (int seed = 1; seed <= fz::rounds(1500); seed++) {
        Rng r(seed);
        std::string text;
        int n = r.range(0, 70);
        for (int i = 0; i < n; i++) text += (r.chance(85) ? r.pick(lines) : (r.chance(30) ? std::string((size_t)r.range(250, 500), 'u') : fz::randomString(r))) + (r.chance(90) ? "\n" : "\r\n");
        mr::PlaylistResult p = mr::parsePlaylist(text);
        CHECK(p.urls.size() <= 32);
        for (const std::string& u : p.urls) CHECK(u.size() <= 300);
    }
}

// ---- DLNA

TEST(fuzz_dlna_soap_ssdp_didl_and_the_headers_of_events_take_anything_a_host_on_the_network_can_send) {
    const std::string envelope =
        "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
        "<u:SetAVTransportURI xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID><CurrentURI>http://a.example/s.mp3</CurrentURI>"
        "<CurrentURIMetaData>&lt;DIDL-Lite&gt;&lt;item&gt;&lt;dc:title&gt;T&lt;/dc:title&gt;&lt;/item&gt;&lt;/DIDL-Lite&gt;</CurrentURIMetaData></u:SetAVTransportURI></s:Body></s:Envelope>";
    const std::string didl =
        "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">"
        "<item id=\"1\" parentID=\"0\"><dc:title>Song</dc:title><dc:creator>Band</dc:creator><upnp:class>object.item.audioItem.musicTrack</upnp:class>"
        "<res protocolInfo=\"http-get:*:audio/flac:*\" duration=\"0:03:21.000\">http://a.example/s.flac</res></item></DIDL-Lite>";
    const std::string search = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: upnp:rootdevice\r\n\r\n";
    for (int seed = 1; seed <= fz::rounds(1500); seed++) {
        Rng r(seed);
        auto damaged = [&](const std::string& s) {
            std::vector<uint8_t> v = r.chance(85) ? fz::mutate(r, bytesOf(s)) : fz::randomBytes(r, r.below(800));
            return std::string(v.begin(), v.end());
        };
        mr::SoapRequest req;
        std::string err;
        std::string action = r.chance(60) ? "\"urn:schemas-upnp-org:service:AVTransport:1#SetAVTransportURI\"" : damaged("urn:x:service:S:1#Play");
        if (mr::parseSoap(action, damaged(envelope), req, err)) CHECK(!req.action.empty());
        else CHECK(!err.empty());
        mr::DidlInfo info;
        if (mr::parseDidl(damaged(didl), info)) {
        }
        mr::SsdpSearch s;
        if (mr::parseSsdpSearch(damaged(search), s)) CHECK(s.mx >= 1 && s.mx <= 5);
        std::string t = damaged("0:03:21.500");
        int sec = mr::parseUpnpTime(t);
        CHECK(sec >= -1);
        (void)mr::formatUpnpTime(r.range(-100, 1000000));
        mr::Callback cb;
        std::string header = r.chance(50) ? "<http://192.168.0.5:49152/cb>" : damaged("<http://h:80/p><http://x/y>");
        if (mr::parseCallback(header, cb)) CHECK(cb.port >= 1 && cb.port <= 65535);
        int to = mr::parseTimeout(damaged("Second-300"));
        CHECK(to >= 1 && to <= 86400 * 7);
        (void)mr::ssdpMatches(fz::randomString(r), fz::randomString(r));
    }
}

// ---- the web API and the group manager

TEST(fuzz_settings_a_patch_is_taken_whole_or_not_at_all_and_what_is_taken_stays_in_range_and_round_trips) {
    for (int seed = 1; seed <= fz::rounds(1500); seed++) {
        Rng r(seed);
        sp::Json patch;
        if (!sp::Json::parse(fz::randomObject(r, 4), patch)) continue;
        // also with the keys of the settings: the generator draws its keys from the protocol, so some are added here
        static const std::vector<std::string> keys = {"deviceName", "webPassword", "controller", "dlna", "httpsInsecure", "inputUrl", "autoplay", "flac", "bufferMs", "players",
                                                       "manualPlayers", "playerDelays", "localOutput", "output", "volume", "muted", "outputDelayMs"};
        std::string text = "{";
        int n = r.range(1, 5);
        for (int i = 0; i < n; i++) text += (i ? "," : "") + std::string("\"") + r.pick(keys) + "\":" + fz::randomJson(r, 3);
        text += "}";
        sp::Json patch2;
        if (sp::Json::parse(text, patch2)) patch = patch2;
        mr::Settings s;
        mr::Settings before = s;
        std::string err;
        bool ok = s.apply(patch, &err);
        if (!ok) {
            CHECK(!err.empty());
            CHECK(s.toJson(true).dump() == before.toJson(true).dump());  // nothing changed
            continue;
        }
        CHECK(s.bufferMs >= mr::kBufferMinMs && s.bufferMs <= mr::kBufferMaxMs);
        CHECK(s.volume >= 0 && s.volume <= 100);
        CHECK(s.players.size() <= 8 && s.manualPlayers.size() <= 8 && s.playerDelays.size() <= 8);
        mr::Settings back;
        std::string err2;
        bool again = back.apply(s.toJson(true), &err2);
        if (!again) printf("  seed %d: what was taken is not accepted again (%s): %s\n", seed, err2.c_str(), s.toJson(true).dump().c_str());
        CHECK(again);
        CHECK(back.toJson(true).dump() == s.toJson(true).dump());
    }
}

TEST(fuzz_group_manager_the_commands_of_any_controller_never_break_the_rules_of_the_settings) {
    for (int seed = 1; seed <= fz::rounds(1500); seed++) {
        Rng r(seed);
        std::vector<mr::GroupPlayerView> views;
        int n = r.range(0, 10);
        for (int i = 0; i < n; i++) {
            mr::GroupPlayerView v;
            v.id = "p" + std::to_string(i);  // the ids of the settings are unique and short
            v.name = fz::randomString(r);
            static const char* states[] = {"ready", "streaming", "connecting", "error", "waiting to connect again", "not in the group"};
            v.state = states[r.below(6)];
            v.error = v.state == "error" ? fz::randomString(r) : "";
            v.address = r.chance(60) ? "192.168.0." + std::to_string(r.range(1, 254)) : "";
            v.selected = r.chance(70);
            views.push_back(v);
        }
        mr::Settings settings;
        for (const auto& v : views) {
            if (v.selected && settings.players.size() < 8) settings.players.push_back(v.id);
        }
        const char* groupId = "AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8";
        sp::GroupManagerState state = mr::groupManagerState(groupId, "Group", r.chance(50), views);
        std::string why = sp::validateGroupState(state);
        if (!why.empty()) printf("  seed %d: %s\n", seed, why.c_str());
        CHECK(why.empty());  // what the server tells controllers always keeps the rules of the role
        sp::GroupManagerState offered = state;
        offered.supportedCommands = {"add_player", "remove_player"};
        sp::Json j;
        if (!sp::Json::parse(fz::randomObject(r, 3), j)) continue;
        sp::GroupCommand c;
        if (!sp::parseGroupCommand(j, offered, c)) continue;
        mr::Settings after = settings;
        if (mr::applyGroupCommand(c, r.chance(80) ? groupId : fz::randomString(r), views, after)) {
            CHECK(after.players.size() <= 8);
            CHECK(after.manualPlayers.size() <= 8);
            mr::Settings back;
            std::string err;
            CHECK(back.apply(after.toJson(true), &err));
        } else {
            CHECK(after.toJson(true).dump() == settings.toJson(true).dump());  // untouched
        }
    }
}
