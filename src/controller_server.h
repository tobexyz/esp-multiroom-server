// The endpoint of this server for Sendspin clients that dial it (the client-initiated mode): controllers (YAACC and others) that play, stop and set the volume of
// the group. It listens on the port of the protocol (8928, path /sendspin) and is announced as _sendspin-server._tcp.
#pragma once
#include <Arduino.h>

namespace controller_server {

constexpr int kPort = 8928;
constexpr const char* kPath = "/sendspin";

/// Starts the listener (once). Call when the network is up.
void start();
/// How many controllers are connected.
int connected();

}  // namespace controller_server
