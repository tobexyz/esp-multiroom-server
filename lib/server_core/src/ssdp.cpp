#include "ssdp.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "hash.h"
#include "upnp_desc.h"

namespace mr {

namespace {
std::string usnOf(const std::string& nt, const std::string& udn) { return nt == udn ? udn : udn + "::" + nt; }

std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}
}  // namespace

std::vector<std::string> ssdpTargets(const std::string& udn) {
    return {"upnp:rootdevice", udn, kDeviceType, kAvTransportType, kRenderingControlType, kConnectionManagerType};
}

std::string ssdpNotify(const std::string& nt, const std::string& udn, const std::string& location, const std::string& server, bool alive) {
    std::string m = "NOTIFY * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n";
    if (alive) m += "CACHE-CONTROL: max-age=" + std::to_string(kSsdpMaxAge) + "\r\nLOCATION: " + location + "\r\n";
    m += "NT: " + nt + "\r\nNTS: " + (alive ? "ssdp:alive" : "ssdp:byebye") + "\r\n";
    if (alive) m += "SERVER: " + server + "\r\n";
    m += "USN: " + usnOf(nt, udn) + "\r\n\r\n";
    return m;
}

std::vector<std::string> ssdpMatches(const std::string& st, const std::string& udn) {
    std::vector<std::string> all = ssdpTargets(udn), out;
    if (st == "ssdp:all") return all;
    for (const std::string& t : all) {
        if (t == st) out.push_back(t);
    }
    return out;
}

std::string ssdpResponse(const std::string& st, const std::string& udn, const std::string& location, const std::string& server) {
    return "HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=" + std::to_string(kSsdpMaxAge) + "\r\nEXT:\r\nLOCATION: " + location + "\r\nSERVER: " + server + "\r\nST: " + st +
           "\r\nUSN: " + usnOf(st, udn) + "\r\n\r\n";
}

bool parseSsdpSearch(const std::string& datagram, SsdpSearch& out) {
    out = SsdpSearch();
    size_t lineEnd = datagram.find("\r\n");
    if (lineEnd == std::string::npos) return false;
    if (lower(datagram.substr(0, 10)) != "m-search *") return false;
    bool man = false, hasSt = false;
    size_t pos = lineEnd + 2;
    while (pos < datagram.size()) {
        size_t end = datagram.find("\r\n", pos);
        if (end == std::string::npos) end = datagram.size();
        std::string line = datagram.substr(pos, end - pos);
        pos = end + 2;
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        std::string key = lower(trim(line.substr(0, colon))), value = trim(line.substr(colon + 1));
        if (key == "man") man = lower(value) == "\"ssdp:discover\"";
        else if (key == "st") {
            out.st = value;
            hasSt = !value.empty();
        } else if (key == "mx") {
            int mx = atoi(value.c_str());
            out.mx = mx < 1 ? 1 : mx > 5 ? 5 : mx;
        }
    }
    return man && hasSt;
}

std::string deviceUuid(const uint8_t publicKey[32]) {
    uint8_t d[32];
    sp::sha256(publicKey, 32, d);
    d[6] = (uint8_t)((d[6] & 0x0F) | 0x50);
    d[8] = (uint8_t)((d[8] & 0x3F) | 0x80);
    char buf[40];
    snprintf(buf, sizeof(buf), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11],
             d[12], d[13], d[14], d[15]);
    return buf;
}

}  // namespace mr
