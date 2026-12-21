// The chunks that wait for one player: a ring of equal slots in one block of memory (allocated once, no heap churn while streaming). When it is full the oldest chunk
// is dropped, never the new one and never a wait: a slow player loses audio, the others are not held up.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mr {

class ChunkQueue {
public:
    struct Item {
        int64_t timestamp;
        const uint8_t* data;
        size_t length;
    };

    /// @param storage {@code slots * slotBytes} bytes that outlive the queue (on the device in PSRAM); null: the queue has its own
    ChunkQueue(size_t slots, size_t slotBytes, uint8_t* storage = nullptr) : slots_(slots), slotBytes_(slotBytes), head_(0), count_(0), dropped_(0) {
        if (slots_ > 0 && slotBytes_ > 0) {
            if (storage != nullptr) {
                data_ = storage;
            } else {
                own_.assign(slots_ * slotBytes_, 0);
                data_ = own_.data();
            }
            meta_.assign(slots_, Meta());
        } else {
            slots_ = 0;
        }
    }

    bool ok() const { return slots_ > 0; }
    bool empty() const { return count_ == 0; }
    size_t size() const { return count_; }
    size_t slotBytes() const { return slotBytes_; }
    uint64_t dropped() const { return dropped_; }

    /// @return the number of chunks that were dropped to make room (0 or 1); (size_t)-1 if the chunk does not fit a slot
    size_t push(int64_t timestamp, const uint8_t* data, size_t length) {
        if (slots_ == 0 || length > slotBytes_) return (size_t)-1;
        size_t dropped = 0;
        if (count_ == slots_) {
            head_ = (head_ + 1) % slots_;
            count_--;
            dropped_++;
            dropped = 1;
        }
        size_t slot = (head_ + count_) % slots_;
        memcpy(data_ + slot * slotBytes_, data, length);
        meta_[slot].timestamp = timestamp;
        meta_[slot].length = length;
        count_++;
        return dropped;
    }

    /// The oldest chunk, or null. The data stays valid until the next push or pop.
    const Item* front() {
        if (count_ == 0) return nullptr;
        item_.timestamp = meta_[head_].timestamp;
        item_.length = meta_[head_].length;
        item_.data = data_ + head_ * slotBytes_;
        return &item_;
    }
    void pop() {
        if (count_ == 0) return;
        head_ = (head_ + 1) % slots_;
        count_--;
    }
    void clear() {
        head_ = 0;
        count_ = 0;
    }
    /// Drops the chunks whose timestamp is {@code from} or later (the newest ones).
    void clearFrom(int64_t from) {
        while (count_ > 0 && meta_[(head_ + count_ - 1) % slots_].timestamp >= from) count_--;
    }

private:
    struct Meta {
        int64_t timestamp = 0;
        size_t length = 0;
    };
    size_t slots_, slotBytes_, head_, count_;
    uint64_t dropped_;
    uint8_t* data_ = nullptr;
    std::vector<uint8_t> own_;
    std::vector<Meta> meta_;
    Item item_;
};

}  // namespace mr
