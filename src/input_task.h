// The input of the server on the device: the task that reads the HTTP stream of the address in the settings, feeds the pipeline and fills the ring.
#pragma once
#include <Arduino.h>

#include <string>

namespace input_task {

/// Starts the task (it idles until {@link play()}).
void begin();
/// Starts or restarts reading the address of the settings.
void play();
/// Stops reading and ends the stream.
void stop();

struct Status {
    std::string state;  // idle, connecting, playing, reconnecting, ended, error
    std::string error;
    std::string title;
    std::string station;
    std::string format;  // "44100 Hz, 2 channels, 16 bit"
    uint64_t bytes = 0;  // received since the start
    uint32_t reconnects = 0;
    bool wanted = false;
};
Status status();
/// Reading or about to read: the Wi-Fi should not move to another access point.
bool active();

}  // namespace input_task
