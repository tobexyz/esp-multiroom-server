// The speaker of the board as a member of the group, as far as it can be decided without the board: it is set up at the start only when it is switched on (the I2S channel with its buffers,
// the audio task and the DAC take about 10 KB of the internal memory, which is scarce), and the group page says what the state is.
#pragma once
#include <string>

namespace mr {

/// True: set up the output at the start. False: leave it out (switched on later, it needs a restart).
inline bool localOutputStartsAtBoot(bool switchedOn) { return switchedOn; }

struct LocalOutputView {
    std::string state;
    std::string error;
};

/// What the group page says about the speaker of the board. {@code startedAtBoot}: the output was set up at the start; {@code dacReady}: the DAC answers; {@code streaming}: a stream runs.
inline LocalOutputView localOutputView(bool switchedOn, bool startedAtBoot, bool dacReady, bool streaming) {
    LocalOutputView v;
    if (!switchedOn) {
        v.state = "not in the group";
    } else if (!startedAtBoot) {
        v.state = "restart needed";
        v.error = "it was switched off at the start: restart the device to use the speaker";
    } else if (!dacReady) {
        v.state = "error";
        v.error = "the DAC is not ready";
    } else {
        v.state = streaming ? "streaming" : "ready";
    }
    return v;
}

}  // namespace mr
