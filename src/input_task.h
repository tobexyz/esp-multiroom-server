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
    bool streamTitle = false;  // the title is the one the station sends (not the name a control point gave)
    std::string station;
    std::string format;  // "44100 Hz, 2 channels, 16 bit"
    uint64_t bytes = 0;  // received since the start
    uint32_t reconnects = 0;
    bool wanted = false;
    bool paused = false;
};
Status status();
/// Plays an address that is not in the settings (a control point of the DLNA renderer chose it); {@code title} is shown until the stream names its own.
void playUrl(const std::string& url, const std::string& title);
/// Stops reading the socket and ends the stream at once (the connection stays open); {@link #resume()} goes on where the reading stopped.
void pause();
/// @return false if nothing was paused (the track must be started again)
bool resume();
/// Seconds of the track that were played (the audio read, less what waits in the ring); 0 before the first sound.
int positionSeconds();
/// Grows each time a track played to its end (not when it was stopped or failed).
uint32_t finishedCount();
/// The address that plays is the one of a control point, not that of the settings.
bool urlFromControlPoint();

/// Reading or about to read: the Wi-Fi should not move to another access point.
bool active();

}  // namespace input_task
