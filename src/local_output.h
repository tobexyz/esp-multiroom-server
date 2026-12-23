// The speaker of this device as a member of the group: the DAC of the board plays the stream like any other player, in sync with them. The server's clock is the clock
// of this device, so the sync needs no clock offset (the offset is 0).
#pragma once
#include <Arduino.h>

#include "group_volume.h"

namespace local_output {

/// Starts the audio output (I2S and the DAC) and joins the group. Call after state::init() and stream::begin().
void begin();
/// True if the output was set up at the start (it is left out when it is switched off then: it takes about 10 KB of the internal memory).
bool startedAtBoot();
/// The settings changed (the delay behind the DAC).
void applySettings();
/// The speaker takes part: switched on in the settings and the DAC is up.
bool enabled();
/// The speaker as a member for the group volume.
bool volumeMember(mr::VolumeMember& member);

struct Status {
    bool playing = false;
    int queuedMs = 0;
    int64_t errorUs = 0;
    uint32_t softInserted = 0, softDropped = 0, resyncs = 0, underruns = 0;
    uint64_t lateDropped = 0;
};
Status status();

}  // namespace local_output
