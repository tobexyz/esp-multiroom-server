#include "check.h"
#include "chunk_queue.h"

TEST(queue_is_first_in_first_out) {
    mr::ChunkQueue q(4, 16);
    CHECK(q.ok());
    uint8_t a[3] = {1, 2, 3}, b[2] = {9, 8};
    CHECK_EQ(q.push(100, a, 3), (size_t)0);
    CHECK_EQ(q.push(200, b, 2), (size_t)0);
    CHECK_EQ(q.size(), (size_t)2);
    const mr::ChunkQueue::Item* f = q.front();
    CHECK(f != nullptr);
    CHECK_EQ(f->timestamp, (int64_t)100);
    CHECK_EQ(f->length, (size_t)3);
    CHECK_EQ(f->data[2], (uint8_t)3);
    q.pop();
    CHECK_EQ(q.front()->timestamp, (int64_t)200);
    q.pop();
    CHECK(q.empty());
    CHECK(q.front() == nullptr);
}

TEST(queue_that_is_full_drops_the_oldest_and_counts_it) {
    mr::ChunkQueue q(3, 8);
    uint8_t d[1] = {0};
    for (int i = 0; i < 3; i++) CHECK_EQ(q.push(i, d, 1), (size_t)0);
    CHECK_EQ(q.push(3, d, 1), (size_t)1);  // the chunk with timestamp 0 went
    CHECK_EQ(q.push(4, d, 1), (size_t)1);
    CHECK_EQ(q.size(), (size_t)3);
    CHECK_EQ(q.front()->timestamp, (int64_t)2);
    CHECK_EQ(q.dropped(), (uint64_t)2);
}

TEST(queue_refuses_a_chunk_that_does_not_fit_a_slot) {
    mr::ChunkQueue q(2, 4);
    uint8_t d[8] = {0};
    CHECK_EQ(q.push(1, d, 8), (size_t)-1);
    CHECK(q.empty());
}

TEST(queue_wraps_around_many_times) {
    mr::ChunkQueue q(5, 4);
    uint8_t d[4];
    for (int i = 0; i < 1000; i++) {
        for (int k = 0; k < 4; k++) d[k] = (uint8_t)(i + k);
        q.push(i, d, 4);
        if (i % 3 == 0 && !q.empty()) q.pop();
    }
    int64_t last = -1;
    while (!q.empty()) {
        CHECK(q.front()->timestamp > last);
        CHECK_EQ(q.front()->data[0], (uint8_t)q.front()->timestamp);
        last = q.front()->timestamp;
        q.pop();
    }
}

TEST(queue_can_be_cleared_from_a_timestamp) {
    mr::ChunkQueue q(8, 4);
    uint8_t d[1] = {0};
    for (int i = 0; i < 6; i++) q.push(i * 10, d, 1);
    q.clearFrom(30);  // 30, 40 and 50 go
    CHECK_EQ(q.size(), (size_t)3);
    q.clear();
    CHECK(q.empty());
}
