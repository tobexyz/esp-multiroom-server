// SSDP, the discovery of UPnP: the messages that announce a MediaRenderer:1, the search of a control point and the answer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mr {

constexpr const char* kSsdpAddress = "239.255.255.250";
constexpr int kSsdpPort = 1900;
constexpr int kSsdpMaxAge = 1800;

/// The six notification types of the device: upnp:rootdevice, its uuid, the device type, the three service types.
std::vector<std::string> ssdpTargets(const std::string& udn);
/// NOTIFY for one target ("ssdp:alive" with a location, "ssdp:byebye" without).
std::string ssdpNotify(const std::string& nt, const std::string& udn, const std::string& location, const std::string& server, bool alive);
/// The targets that a search for {@code st} asks for (ssdp:all: all six; else the one that equals it; none if it is not ours).
std::vector<std::string> ssdpMatches(const std::string& st, const std::string& udn);
/// The answer to a search for one target.
std::string ssdpResponse(const std::string& st, const std::string& udn, const std::string& location, const std::string& server);

struct SsdpSearch {
    std::string st;
    int mx = 1;  // seconds, 1 to 5
};
/// @return false if the datagram is not an M-SEARCH with MAN ssdp:discover and an ST
bool parseSsdpSearch(const std::string& datagram, SsdpSearch& out);

/// The UUID (version 5 layout) of a device, from its public key: "xxxxxxxx-xxxx-5xxx-yxxx-xxxxxxxxxxxx".
std::string deviceUuid(const uint8_t publicKey[32]);

}  // namespace mr
