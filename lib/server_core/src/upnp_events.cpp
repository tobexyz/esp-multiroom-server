#include "upnp_events.h"

#include <cstdio>
#include <cstdlib>

namespace mr {

bool parseCallback(const std::string& header, Callback& out) {
    size_t pos = 0;
    while ((pos = header.find('<', pos)) != std::string::npos) {
        size_t end = header.find('>', pos);
        if (end == std::string::npos) return false;
        std::string url = header.substr(pos + 1, end - pos - 1);
        pos = end + 1;
        if (url.compare(0, 7, "http://") != 0) continue;
        std::string rest = url.substr(7);
        size_t slash = rest.find('/');
        std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
        Callback c;
        c.path = slash == std::string::npos ? "/" : rest.substr(slash);
        size_t colon = authority.rfind(':');
        if (colon != std::string::npos) {
            c.host = authority.substr(0, colon);
            c.port = atoi(authority.c_str() + colon + 1);
        } else {
            c.host = authority;
        }
        if (c.host.empty() || c.port <= 0 || c.port > 65535) continue;
        out = c;
        return true;
    }
    return false;
}

int parseTimeout(const std::string& header) {
    const int kDefault = 1800;
    if (header.compare(0, 7, "Second-") != 0) return kDefault;
    int v = atoi(header.c_str() + 7);
    return v > 0 && v <= kDefault ? v : kDefault;
}

std::string Subscriptions::add(const std::string& service, const Callback& callback, int timeoutSeconds, int64_t now) {
    uint32_t r[4];
    for (int i = 0; i < 4; i++) {
        if (random_) {
            r[i] = random_();
        } else {
            counter_ = counter_ * 1664525u + 1013904223u;
            r[i] = counter_;
        }
    }
    char sid[48];
    snprintf(sid, sizeof(sid), "uuid:%08x-%04x-4%03x-a%03x-%08x%04x", (unsigned)r[0], (unsigned)(r[1] & 0xFFFF), (unsigned)((r[1] >> 16) & 0xFFF), (unsigned)(r[2] & 0xFFF),
             (unsigned)r[3], (unsigned)((r[2] >> 16) & 0xFFFF));
    // the oldest of this service goes when there are too many
    size_t count = 0;
    for (const Entry& e : entries_) count += e.service == service ? 1 : 0;
    while (count >= kMaxPerService) {
        for (size_t i = 0; i < entries_.size(); i++) {
            if (entries_[i].service == service) {
                entries_.erase(entries_.begin() + (long)i);
                break;
            }
        }
        count--;
    }
    Entry e;
    e.sid = sid;
    e.service = service;
    e.callback = callback;
    e.expires = now + timeoutSeconds;
    entries_.push_back(e);
    return e.sid;
}

bool Subscriptions::renew(const std::string& sid, int timeoutSeconds, int64_t now) {
    for (Entry& e : entries_) {
        if (e.sid == sid) {
            e.expires = now + timeoutSeconds;
            return true;
        }
    }
    return false;
}

bool Subscriptions::remove(const std::string& sid) {
    for (size_t i = 0; i < entries_.size(); i++) {
        if (entries_[i].sid == sid) {
            entries_.erase(entries_.begin() + (long)i);
            return true;
        }
    }
    return false;
}

void Subscriptions::expire(int64_t now) {
    for (size_t i = 0; i < entries_.size();) {
        if (entries_[i].expires < now) entries_.erase(entries_.begin() + (long)i);
        else i++;
    }
}

std::vector<Subscriptions::Entry> Subscriptions::list(const std::string& service) const {
    std::vector<Entry> out;
    for (const Entry& e : entries_) {
        if (e.service == service) out.push_back(e);
    }
    return out;
}

uint32_t Subscriptions::nextSeq(const std::string& sid) {
    for (Entry& e : entries_) {
        if (e.sid == sid) return e.seq++;
    }
    return 0;
}

void Subscriptions::delivered(const std::string& sid) {
    for (Entry& e : entries_) {
        if (e.sid == sid) e.failures = 0;
    }
}

void Subscriptions::failed(const std::string& sid) {
    for (size_t i = 0; i < entries_.size(); i++) {
        if (entries_[i].sid == sid) {
            if (++entries_[i].failures >= 3) entries_.erase(entries_.begin() + (long)i);
            return;
        }
    }
}

void Subscriptions::initialSent(const std::string& sid) {
    for (Entry& e : entries_) {
        if (e.sid == sid) e.initialPending = false;
    }
}

}  // namespace mr
