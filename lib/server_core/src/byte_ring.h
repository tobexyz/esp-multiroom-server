// A ring of bytes for one writer (the input task) and one reader (the streaming task): the audio waits here between the network and the players. No locks: the
// two ends only change their own index.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mr {

class ByteRing {
public:
    /// @param storage a block of memory of {@code capacity} bytes that outlives the ring (on the device in PSRAM); null: the ring has its own
    explicit ByteRing(size_t capacity, uint8_t* storage = nullptr) : capacity_(capacity), head_(0), tail_(0) {
        if (storage == nullptr) {
            own_.assign(capacity_, 0);
            data_ = own_.data();
        } else {
            data_ = storage;
        }
    }

    size_t capacity() const { return capacity_; }
    size_t size() const { return tail_.load(std::memory_order_acquire) - head_.load(std::memory_order_acquire); }
    size_t freeBytes() const { return capacity_ - size(); }

    /// @return the number of bytes taken (fewer than offered when the ring is full)
    size_t write(const uint8_t* data, size_t len) {
        size_t tail = tail_.load(std::memory_order_relaxed);
        size_t room = capacity_ - (tail - head_.load(std::memory_order_acquire));
        size_t n = len < room ? len : room;
        size_t pos = tail % capacity_;
        size_t first = n < capacity_ - pos ? n : capacity_ - pos;
        memcpy(data_ + pos, data, first);
        if (n > first) memcpy(data_, data + first, n - first);
        tail_.store(tail + n, std::memory_order_release);
        return n;
    }

    /// @return the number of bytes given (fewer than asked when the ring holds fewer)
    size_t read(uint8_t* out, size_t len) {
        size_t head = head_.load(std::memory_order_relaxed);
        size_t have = tail_.load(std::memory_order_acquire) - head;
        size_t n = len < have ? len : have;
        size_t pos = head % capacity_;
        size_t first = n < capacity_ - pos ? n : capacity_ - pos;
        memcpy(out, data_ + pos, first);
        if (n > first) memcpy(out + first, data_, n - first);
        head_.store(head + n, std::memory_order_release);
        return n;
    }

    /// Only from the reader's side (or when the writer is idle).
    void clear() { head_.store(tail_.load(std::memory_order_acquire), std::memory_order_release); }

private:
    size_t capacity_;
    uint8_t* data_;
    std::vector<uint8_t> own_;
    std::atomic<size_t> head_;
    std::atomic<size_t> tail_;
};

}  // namespace mr
