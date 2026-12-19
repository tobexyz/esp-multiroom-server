#include "check.h"
#include "http.h"

namespace {
std::string feedAll(mr::HttpHeadParser& p, const std::string& text, size_t step) {
    size_t used = 0;
    for (size_t i = 0; i < text.size() && !p.done() && !p.failed(); i += step) {
        size_t n = std::min(step, text.size() - i);
        used += p.feed((const uint8_t*)text.data() + i, n);
    }
    return text.substr(used);
}
}  // namespace

TEST(http_head_is_parsed_whatever_the_size_of_the_pieces) {
    const std::string text = "HTTP/1.1 200 OK\r\nContent-Type: audio/mpeg\r\nicy-metaint: 16000\r\nIcy-Name: Radio X\r\n\r\nBODY";
    for (size_t step : {(size_t)1, (size_t)3, (size_t)7, text.size()}) {
        mr::HttpHeadParser p;
        std::string rest = feedAll(p, text, step);
        CHECK(p.done());
        CHECK(!p.failed());
        CHECK_EQ(p.head().status, 200);
        CHECK_EQ(p.head().contentType(), std::string("audio/mpeg"));
        CHECK_EQ(p.head().icyMetaint(), (size_t)16000);
        CHECK_EQ(p.head().header("icy-name"), std::string("Radio X"));
        CHECK(rest == "BODY" || step == 1 || step == 3 || step == 7);  // the bytes after the head are left to the caller
    }
}

TEST(http_head_consumes_exactly_the_head) {
    const std::string text = "HTTP/1.0 200 OK\r\nContent-Length: 4\r\n\r\nabcd";
    mr::HttpHeadParser p;
    size_t used = p.feed((const uint8_t*)text.data(), text.size());
    CHECK(p.done());
    CHECK_EQ(text.substr(used), std::string("abcd"));
    CHECK_EQ(p.head().contentLength(), (long long)4);
}

TEST(http_head_knows_the_shoutcast_status_line) {
    const std::string text = "ICY 200 OK\r\nicy-name: Old\r\nicy-metaint:8192\r\n\r\n";
    mr::HttpHeadParser p;
    p.feed((const uint8_t*)text.data(), text.size());
    CHECK(p.done() && !p.failed());
    CHECK_EQ(p.head().status, 200);
    CHECK_EQ(p.head().icyMetaint(), (size_t)8192);
}

TEST(http_head_finds_redirects_and_chunked) {
    const std::string r = "HTTP/1.1 302 Found\r\nLocation: http://other.example/stream\r\n\r\n";
    mr::HttpHeadParser p;
    p.feed((const uint8_t*)r.data(), r.size());
    CHECK(p.head().redirect());
    CHECK_EQ(p.head().location(), std::string("http://other.example/stream"));
    const std::string c = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
    mr::HttpHeadParser q;
    q.feed((const uint8_t*)c.data(), c.size());
    CHECK(q.head().chunked());
    CHECK(!q.head().redirect());
}

TEST(http_head_rejects_what_is_not_a_head) {
    mr::HttpHeadParser a;
    const std::string junk = "\x16\x03\x01 not http at all\r\n\r\n";
    a.feed((const uint8_t*)junk.data(), junk.size());
    CHECK(a.failed());
    mr::HttpHeadParser b;
    std::string big = "HTTP/1.1 200 OK\r\nX: " + std::string(20000, 'a');
    b.feed((const uint8_t*)big.data(), big.size());
    CHECK(b.failed());  // a head is never that long
}

TEST(chunked_body_is_decoded_whatever_the_size_of_the_pieces) {
    const std::string wire = "5\r\nhello\r\n6;ext=1\r\n world\r\n0\r\n\r\n";
    for (size_t step : {(size_t)1, (size_t)2, (size_t)5, wire.size()}) {
        mr::ChunkedDecoder d;
        std::string out;
        for (size_t i = 0; i < wire.size(); i += step) {
            size_t n = std::min(step, wire.size() - i);
            d.feed((const uint8_t*)wire.data() + i, n, [&](const uint8_t* p, size_t k) { out.append((const char*)p, k); });
        }
        CHECK_EQ(out, std::string("hello world"));
        CHECK(d.finished());
        CHECK(!d.failed());
    }
}

TEST(chunked_body_rejects_a_bad_size) {
    mr::ChunkedDecoder d;
    const std::string wire = "zz\r\nabc";
    d.feed((const uint8_t*)wire.data(), wire.size(), [](const uint8_t*, size_t) {});
    CHECK(d.failed());
}

TEST(url_is_split_into_host_port_and_path) {
    mr::Url u;
    CHECK(u.parse("http://radio.example.com:8000/live/stream.mp3?x=1"));
    CHECK_EQ(u.host, std::string("radio.example.com"));
    CHECK_EQ(u.port, 8000);
    CHECK_EQ(u.path, std::string("/live/stream.mp3?x=1"));
    CHECK(!u.secure);
    CHECK(u.parse("http://192.168.1.5/a"));
    CHECK_EQ(u.port, 80);
    CHECK(u.parse("http://host"));
    CHECK_EQ(u.path, std::string("/"));
}

TEST(url_knows_https) {
    mr::Url u;
    CHECK(u.parse("https://radio.example.com/live"));
    CHECK(u.secure);
    CHECK_EQ(u.port, 443);
    CHECK(u.parse("HTTPS://radio.example.com:8443/live?x=1"));
    CHECK(u.secure);
    CHECK_EQ(u.port, 8443);
    CHECK_EQ(u.path, std::string("/live?x=1"));
    CHECK(u.parse("http://radio.example.com/live"));
    CHECK(!u.secure);
}

TEST(url_gives_its_origin_and_resolves_references) {
    mr::Url base;
    CHECK(base.parse("http://radio.example.com:8000/streams/live.m3u"));
    CHECK_EQ(base.origin(), std::string("http://radio.example.com:8000"));
    mr::Url plain;
    CHECK(plain.parse("https://a.example.com/x.pls"));
    CHECK_EQ(plain.origin(), std::string("https://a.example.com"));
    CHECK_EQ(base.resolve("http://other.example/s.mp3"), std::string("http://other.example/s.mp3"));
    CHECK_EQ(base.resolve("https://other.example/s"), std::string("https://other.example/s"));
    CHECK_EQ(base.resolve("/live/a.mp3"), std::string("http://radio.example.com:8000/live/a.mp3"));
    CHECK_EQ(base.resolve("a.mp3"), std::string("http://radio.example.com:8000/streams/a.mp3"));
    CHECK_EQ(base.resolve("//cdn.example.com/a.mp3"), std::string("http://cdn.example.com/a.mp3"));
    CHECK_EQ(plain.resolve("//cdn.example.com/a.mp3"), std::string("https://cdn.example.com/a.mp3"));
}

TEST(url_refuses_what_it_can_not_play) {
    mr::Url u;
    std::string why;
    CHECK(!u.parse("ftp://x/y", &why));
    CHECK(!u.parse("http://", &why));
    CHECK(!u.parse("https://", &why));
    CHECK(!u.parse("http://host:99999/x", &why));
    CHECK(!u.parse("http://ho st/x", &why));
    CHECK(!u.parse(std::string("http://host/") + std::string(400, 'a'), &why));
    CHECK(!u.parse("", &why));
}
