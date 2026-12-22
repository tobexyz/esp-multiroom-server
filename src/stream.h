// The stream of the server: the ring that the input fills, the engine that cuts it into timed chunks, and the task that runs the engine.
#pragma once
#include <Arduino.h>

#include "byte_ring.h"
#include "stream_engine.h"
#include "viz_tap.h"

namespace stream {

/// Allocates the ring (in PSRAM) and starts the task of the engine.
void begin();

/// The audio goes in here (one writer: the input task).
mr::ByteRing& ring();

/// The tap of the visualizer connections: they add themselves to it and it analyses the audio for them (see viz_tap.h).
mr::VizTap& viz();
/// False if the stream could not be set up (no memory for the audio buffer): there is no tap then, and no visualizer role is served.
bool vizReady();

/// The members of the group get the chunks.
void addMember(mr::ChunkMember* member);
/// A member that was added while a stream runs takes part from now on (its start and the chunks that follow).
void joinMember(mr::ChunkMember* member);
/// The format of the audio in the ring (a change ends the stream that runs).
void setFormat(const sp::PcmFormat& format);
/// Ends the stream and drops the audio in the ring.
void stop();
/// The format of the stream that runs. @return false if none runs
bool currentFormat(sp::PcmFormat& out);

bool running();
uint32_t stalls();
uint64_t chunksSent();
/// The audio in the ring in milliseconds (0 without a format).
int bufferedMs();

}  // namespace stream
