// The buffer at the players: how far ahead of the sound the server sends (and how long after the start the first sound plays) and how many chunks of 20 ms the queue of one
// player holds. A stall of the network that is shorter than the buffer is not heard; one that is longer drops audio.
#pragma once

namespace mr {

constexpr int kBufferMinMs = 200;
constexpr int kBufferMaxMs = 3000;  // 190 chunks of 3.8 KB are 730 KB of PSRAM for each player
constexpr int kBufferDefaultMs = 1500;
constexpr int kChunkMs = 20;

/// The chunks that the queue between the engine and the link of one player holds: the buffer, and 40 more (0.8 s) for a socket that does not take data for a while, so that the
/// queue does not drop the oldest chunk while the stall lasts.
constexpr int playerQueueSlots(int bufferMs) {
    return (bufferMs < kBufferMinMs ? kBufferMinMs : bufferMs > kBufferMaxMs ? kBufferMaxMs : bufferMs) / kChunkMs + 40;
}

}  // namespace mr
