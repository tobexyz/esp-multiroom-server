#include "check.h"
#include "byte_ring.h"

TEST(ring_gives_back_what_was_written_in_order) {
    mr::ByteRing r(16);
    uint8_t in[10], out[10];
    for (int i = 0; i < 10; i++) in[i] = (uint8_t)i;
    CHECK_EQ(r.write(in, 10), (size_t)10);
    CHECK_EQ(r.size(), (size_t)10);
    CHECK_EQ(r.freeBytes(), (size_t)6);
    CHECK_EQ(r.read(out, 4), (size_t)4);
    CHECK_EQ(out[3], (uint8_t)3);
    CHECK_EQ(r.size(), (size_t)6);
}

TEST(ring_takes_only_what_fits_and_wraps) {
    mr::ByteRing r(8);
    uint8_t in[20], out[20];
    for (int i = 0; i < 20; i++) in[i] = (uint8_t)(i + 1);
    CHECK_EQ(r.write(in, 20), (size_t)8);  // the rest is for the caller to offer again
    CHECK_EQ(r.read(out, 5), (size_t)5);
    CHECK_EQ(r.write(in + 8, 12), (size_t)5);  // wraps around the end
    CHECK_EQ(r.size(), (size_t)8);
    CHECK_EQ(r.read(out, 20), (size_t)8);
    const uint8_t expected[8] = {6, 7, 8, 9, 10, 11, 12, 13};
    CHECK(memcmp(out, expected, 8) == 0);
    CHECK_EQ(r.read(out, 1), (size_t)0);
}

TEST(ring_can_be_cleared) {
    mr::ByteRing r(8);
    uint8_t d[4] = {1, 2, 3, 4};
    r.write(d, 4);
    r.clear();
    CHECK_EQ(r.size(), (size_t)0);
    CHECK_EQ(r.freeBytes(), (size_t)8);
}

TEST(ring_survives_many_rounds) {
    mr::ByteRing r(37);
    uint8_t next = 0, expect = 0;
    for (int round = 0; round < 5000; round++) {
        uint8_t buf[11];
        size_t want = (size_t)(round % 11) + 1;
        for (size_t i = 0; i < want; i++) buf[i] = (uint8_t)(next + i);
        size_t put = r.write(buf, want);
        next = (uint8_t)(next + put);
        uint8_t out[7];
        size_t got = r.read(out, (size_t)(round % 7) + 1);
        for (size_t i = 0; i < got; i++) CHECK_EQ(out[i], (uint8_t)(expect + i));
        expect = (uint8_t)(expect + got);
    }
}
