// The DLNA / UPnP renderer of the server: SSDP discovery, the description of the device and of its three services, SOAP control, eventing. A control point (YAACC,
// BubbleUPnP, Kodi, ...) that picks this device plays an address on the group: the audio comes through the same input as the address of the Stream tab.
#pragma once
#include <Arduino.h>

#include <string>

namespace dlna {

/// Registers the routes on the web server (before web_core::start()) and starts the task.
void begin();

struct Status {
    bool enabled = false;
    bool announced = false;     // SSDP is on the network
    std::string state;          // the TransportState
    std::string title;
    std::string uri;
    std::string error;
    int subscribers = 0;
    uint32_t actions = 0;       // SOAP actions handled
};
Status status();

}  // namespace dlna
