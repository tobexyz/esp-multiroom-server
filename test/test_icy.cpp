#include "check.h"
#include "icy.h"

namespace {
std::string block(const std::string& text) {
    std::string b = text;
    size_t blocks = (b.size() + 15) / 16;
    b.resize(blocks * 16, '\0');
    return std::string(1, (char)blocks) + b;
}
}  // namespace

TEST(icy_without_metadata_passes_everything) {
    mr::IcyDemux d(0);
    std::string out;
    std::string in(1000, 'x');
    d.feed((const uint8_t*)in.data(), in.size(), [&](const uint8_t* p, size_t n) { out.append((const char*)p, n); });
    CHECK_EQ(out, in);
}

TEST(icy_metadata_is_taken_out_whatever_the_size_of_the_pieces) {
    const size_t metaint = 10;
    std::string wire = std::string(10, 'a') + block("StreamTitle='Artist - Song';") + std::string(10, 'b') + std::string(1, '\0') + std::string(5, 'c');
    for (size_t step : {(size_t)1, (size_t)4, (size_t)9, wire.size()}) {
        mr::IcyDemux d(metaint);
        std::string out;
        for (size_t i = 0; i < wire.size(); i += step) {
            size_t n = std::min(step, wire.size() - i);
            d.feed((const uint8_t*)wire.data() + i, n, [&](const uint8_t* p, size_t k) { out.append((const char*)p, k); });
        }
        CHECK_EQ(out, std::string(10, 'a') + std::string(10, 'b') + std::string(5, 'c'));
        CHECK_EQ(d.title(), std::string("Artist - Song"));
    }
}

TEST(icy_title_changes_are_reported_once) {
    mr::IcyDemux d(4);
    const std::string one = block("StreamTitle='One';"), two = block("StreamTitle='Two';");
    std::string first = "aaaa" + one + "bbbb";
    std::string second = one + "cccc" + two;
    std::string out;
    auto sink = [&](const uint8_t* p, size_t n) { out.append((const char*)p, n); };
    d.feed((const uint8_t*)first.data(), first.size(), sink);
    CHECK(d.takeTitleChanged());
    CHECK(!d.takeTitleChanged());
    CHECK_EQ(d.title(), std::string("One"));
    d.feed((const uint8_t*)second.data(), second.size(), sink);  // the same title again: no change; then another one
    CHECK(d.takeTitleChanged());
    CHECK_EQ(d.title(), std::string("Two"));
    CHECK_EQ(out, std::string("aaaabbbbcccc"));
}

TEST(icy_title_may_have_quotes_and_is_limited) {
    CHECK_EQ(mr::IcyDemux::titleOf("StreamTitle='Rock'n'Roll - X';StreamUrl='http://a';"), std::string("Rock'n'Roll - X"));
    CHECK_EQ(mr::IcyDemux::titleOf("StreamUrl='x';"), std::string(""));
    CHECK_EQ(mr::IcyDemux::titleOf("StreamTitle='';"), std::string(""));
    std::string longTitle = "StreamTitle='" + std::string(500, 'z') + "';";
    CHECK(mr::IcyDemux::titleOf(longTitle).size() <= 200);
}
