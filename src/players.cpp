#include "players.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include <map>

#include "event_log.h"
#include "kit_guard.h"
#include "state.h"
#include "stream.h"

namespace players {

namespace {

struct Known {
    std::string name;
    IPAddress ip;
    uint16_t port = 8928;
    std::string path = "/sendspin";
    uint32_t seen = 0;
    bool manual = false;  // added by its address (settings.manualPlayers), not found by the search
};

SemaphoreHandle_t gMutex = nullptr;
std::map<std::string, Known> gKnown;
std::map<std::string, PlayerLink*> gLinks;
volatile bool gRescan = false;
const size_t kMaxLinks = 8;

std::string idOf(const String& host, const IPAddress& ip) {
    std::string id = host.c_str();
    for (char& c : id) c = (char)tolower((unsigned char)c);
    return id.empty() ? std::string(ip.toString().c_str()) : id;
}

/// The players that were added by their address: the address is resolved (a name needs the DNS, so not under the lock) and the links get it; those that are not in the
/// settings any more are forgotten. Also runs with every search, so a name that could not be resolved yet is tried again.
void resolveManual() {
    if (gMutex == nullptr) return;
    mr::Settings settings = state::settings();
    std::vector<std::pair<std::string, Known>> resolved;
    for (const mr::ManualPlayer& m : settings.manualPlayers) {
        IPAddress ip;
        if (!ip.fromString(m.host.c_str())) {
            if (WiFi.status() != WL_CONNECTED || !WiFi.hostByName(m.host.c_str(), ip)) continue;
        }
        Known k;
        k.ip = ip;
        k.port = (uint16_t)m.port;
        k.path = m.path;
        k.name = m.name.empty() ? m.id : m.name;
        k.seen = millis();
        k.manual = true;
        resolved.push_back(std::make_pair(m.id, k));
    }
    kit::Guard g(gMutex);
    for (auto it = gKnown.begin(); it != gKnown.end();) {
        bool keep = !it->second.manual;
        for (const mr::ManualPlayer& m : settings.manualPlayers) keep = keep || m.id == it->first;
        if (keep) ++it;
        else it = gKnown.erase(it);
    }
    for (const auto& r : resolved) {
        gKnown[r.first] = r.second;
        auto link = gLinks.find(r.first);
        if (link != gLinks.end()) link->second->setAddress(r.second.ip, r.second.port, r.second.path, r.second.name);
    }
}

void search() {
    if (WiFi.status() != WL_CONNECTED) return;
    int n = MDNS.queryService("sendspin", "tcp");
    if (n <= 0) return;
    for (int i = 0; i < n && i < 32; i++) {
        IPAddress ip = MDNS.address(i);
        if (ip == WiFi.localIP() || ip == IPAddress((uint32_t)0)) continue;  // not this device
        std::string id = idOf(MDNS.hostname(i), ip);
        Known k;
        k.ip = ip;
        k.port = MDNS.port(i);
        String name = MDNS.txt(i, "name");
        String path = MDNS.txt(i, "path");
        k.name = name.length() ? name.c_str() : id;
        if (path.length()) k.path = path.c_str();
        k.seen = millis();
        kit::Guard g(gMutex);
        auto existing = gKnown.find(id);
        if (existing != gKnown.end() && existing->second.manual) continue;  // an address that was given by hand wins over the announcement
        bool isNew = existing == gKnown.end();
        gKnown[id] = k;
        if (isNew) event_log::add("player found: %s (%s)", k.name.c_str(), ip.toString().c_str());
        auto link = gLinks.find(id);
        if (link != gLinks.end()) link->second->setAddress(k.ip, k.port, k.path, k.name);
    }
}

void task(void*) {
    uint32_t last = 0;
    for (;;) {
        if (gRescan || millis() - last > 10000 || last == 0) {
            gRescan = false;
            last = millis();
            resolveManual();
            search();
            applySettings();  // the addresses are known now (or have changed): two chosen entries for one device are found and one of them is not connected
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

}  // namespace

void begin() {
    if (gMutex != nullptr) return;
    gMutex = xSemaphoreCreateMutex();
    xTaskCreate(task, "players", 6144, nullptr, 2, nullptr);
}

void rescan() { gRescan = true; }

void applySettings() {
    if (gMutex == nullptr) return;
    resolveManual();
    mr::Settings settings = state::settings();
    std::vector<std::string> chosen = settings.players;
    kit::Guard g(gMutex);
    for (auto& entry : gLinks) {
        bool in = false;
        for (const std::string& id : chosen) in = in || id == entry.first;
        if (!in && entry.second->enabled()) {
            entry.second->setEnabled(false);
            event_log::add("%s left the group", entry.first.c_str());
        }
    }
    // a device takes one server at a time: two chosen entries that are the same address (a device found by its name and added by its address, for example) would be two
    // connections to it, and the second would be turned away. The first one in the list is kept.
    std::map<std::string, std::string> addressOwner;
    for (const std::string& id : chosen) {
        auto where = gKnown.find(id);
        if (where != gKnown.end()) {
            std::string address = std::string(where->second.ip.toString().c_str()) + ":" + std::to_string(where->second.port);
            auto owner = addressOwner.find(address);
            if (owner != addressOwner.end()) {
                auto twin = gLinks.find(id);
                if (twin != gLinks.end() && twin->second->enabled()) {
                    twin->second->setEnabled(false);
                    event_log::add("%s is the same device as %s: not connected twice", id.c_str(), owner->second.c_str());
                }
                continue;
            }
            addressOwner[address] = id;
        }
        PlayerLink* link;
        auto found = gLinks.find(id);
        if (found == gLinks.end()) {
            if (gLinks.size() >= kMaxLinks) continue;
            link = new PlayerLink(id);
            gLinks[id] = link;
            link->begin();
            stream::addMember(link);
        } else {
            link = found->second;
        }
        auto k = gKnown.find(id);
        if (k != gKnown.end()) link->setAddress(k->second.ip, k->second.port, k->second.path, k->second.name);
        auto delay = settings.playerDelays.find(id);
        link->requestDelay(delay == settings.playerDelays.end() ? -1 : delay->second);
        if (!link->enabled()) {
            link->setEnabled(true);
            event_log::add("%s joined the group", id.c_str());
            stream::joinMember(link);  // a stream runs: the player takes part at once
        }
    }
}

bool setPlayerVolume(const std::string& id, int percent) {
    if (gMutex == nullptr || percent < 0 || percent > 100) return false;
    kit::Guard g(gMutex);
    auto l = gLinks.find(id);
    if (l == gLinks.end() || !l->second->enabled()) return false;
    PlayerLink::Status s = l->second->status();
    if (!s.connected || !s.supportsVolume) return false;
    l->second->requestVolume(percent);
    return true;
}

bool setPlayerMute(const std::string& id, bool muted) {
    if (gMutex == nullptr) return false;
    kit::Guard g(gMutex);
    auto l = gLinks.find(id);
    if (l == gLinks.end() || !l->second->enabled()) return false;
    PlayerLink::Status s = l->second->status();
    if (!s.connected || !s.supportsMute) return false;
    l->second->requestMute(muted);
    return true;
}

void connectedMembers(std::vector<mr::VolumeMember>& members, std::vector<PlayerLink*>& links) {
    members.clear();
    links.clear();
    if (gMutex == nullptr) return;
    kit::Guard g(gMutex);
    for (auto& entry : gLinks) {
        PlayerLink* link = entry.second;
        if (!link->enabled()) continue;
        PlayerLink::Status s = link->status();
        if (!s.connected || (s.state != "ready" && s.state != "streaming")) continue;
        mr::VolumeMember m;
        m.volume = s.volume < 0 ? 0 : s.volume;
        m.supportsVolume = s.supportsVolume && s.volume >= 0;
        m.muted = s.muted == 1;
        m.supportsMute = s.supportsMute;
        members.push_back(m);
        links.push_back(link);
    }
}

std::vector<Entry> list() {
    std::vector<Entry> out;
    if (gMutex == nullptr) return out;
    mr::Settings settings = state::settings();
    std::vector<std::string> chosen = settings.players;
    kit::Guard g(gMutex);
    std::map<std::string, bool> seen;
    auto fill = [&](const std::string& id) {
        Entry e;
        e.id = id;
        auto k = gKnown.find(id);
        if (k != gKnown.end()) {
            e.found = true;
            e.name = k->second.name;
            e.address = std::string(k->second.ip.toString().c_str()) + ":" + std::to_string(k->second.port);
        } else {
            e.name = id;
        }
        for (const std::string& c : chosen) e.selected = e.selected || c == id;
        auto delay = settings.playerDelays.find(id);
        e.delayMs = delay == settings.playerDelays.end() ? -1 : delay->second;
        auto l = gLinks.find(id);
        if (l != gLinks.end()) {
            e.hasLink = true;
            e.link = l->second->status();
            if (!e.link.name.empty()) e.name = e.link.name;
        }
        out.push_back(e);
    };
    for (const auto& k : gKnown) {
        seen[k.first] = true;
        fill(k.first);
    }
    for (const std::string& id : chosen) {
        if (!seen.count(id)) fill(id);
    }
    return out;
}

}  // namespace players
