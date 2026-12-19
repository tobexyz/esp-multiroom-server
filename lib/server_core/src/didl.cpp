#include "didl.h"

#include <cstdio>
#include <cstdlib>

#include "xml_text.h"

namespace mr {

bool parseDidl(const std::string& didl, DidlInfo& out) {
    out = DidlInfo();
    std::string item;
    if (didl.find("<item") == std::string::npos || !xml::element(didl, "item", item)) return false;
    std::string v;
    if (xml::element(item, "title", v)) out.title = xml::unescape(v);
    if (xml::element(item, "creator", v)) out.creator = xml::unescape(v);
    if (out.creator.empty() && xml::element(item, "artist", v)) out.creator = xml::unescape(v);
    if (xml::element(item, "class", v)) out.upnpClass = xml::unescape(v);
    size_t res = item.find("<res");
    if (res != std::string::npos && (res + 4 >= item.size() || item[res + 4] == ' ' || item[res + 4] == '>')) {
        size_t end = item.find('>', res);
        if (end != std::string::npos) {
            std::string tag = item.substr(res + 1, end - res - 1);
            std::string info, duration;
            if (xml::attribute(tag, "protocolInfo", info)) {
                // http-get:*:audio/flac:*
                size_t a = info.find(':'), b = a == std::string::npos ? a : info.find(':', a + 1), c = b == std::string::npos ? b : info.find(':', b + 1);
                if (c != std::string::npos) out.mime = info.substr(b + 1, c - b - 1);
            }
            if (xml::attribute(tag, "duration", duration)) out.durationSeconds = parseUpnpTime(duration);
        }
    }
    return true;
}

int parseUpnpTime(const std::string& text) {
    int h = 0, m = 0, s = 0;
    if (sscanf(text.c_str(), "%d:%d:%d", &h, &m, &s) != 3) return -1;
    if (h < 0 || m < 0 || m > 59 || s < 0 || s > 59) return -1;
    return h * 3600 + m * 60 + s;
}

std::string formatUpnpTime(int seconds) {
    if (seconds < 0) seconds = 0;
    char buf[24];
    snprintf(buf, sizeof(buf), "%d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    return buf;
}

}  // namespace mr
