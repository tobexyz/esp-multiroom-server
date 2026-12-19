// The subscriptions of UPnP eventing: who asked for the events of which service, until when, and the numbers a NOTIFY carries. No sockets: the owner sends the messages.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace mr {

struct Callback {
    std::string host;
    int port = 80;
    std::string path = "/";
};
/// The first http:// address in the CALLBACK header ("<http://host:port/path>").
bool parseCallback(const std::string& header, Callback& out);
/// "Second-300" -> 300; "infinite", nothing and too long give the default of 1800 seconds.
int parseTimeout(const std::string& header);

class Subscriptions {
public:
    struct Entry {
        std::string sid;
        std::string service;
        Callback callback;
        int64_t expires = 0;
        uint32_t seq = 0;
        int failures = 0;
        bool initialPending = true;  // the first event (the whole state) is still to be sent
    };
    static const size_t kMaxPerService = 4;

    /// The numbers for the ids come from here (the device's random number generator); the default is a counter, for the tests.
    void setRandom(const std::function<uint32_t()>& random) { random_ = random; }

    /// @param now seconds on any monotonic clock. @return the SID
    std::string add(const std::string& service, const Callback& callback, int timeoutSeconds, int64_t now);
    bool renew(const std::string& sid, int timeoutSeconds, int64_t now);
    bool remove(const std::string& sid);
    void expire(int64_t now);
    std::vector<Entry> list(const std::string& service) const;
    /// The SEQ for the next NOTIFY to this subscriber (0, 1, 2...).
    uint32_t nextSeq(const std::string& sid);
    void delivered(const std::string& sid);
    /// A NOTIFY did not get through; the third in a row drops the subscriber.
    void failed(const std::string& sid);
    void initialSent(const std::string& sid);

private:
    std::vector<Entry> entries_;
    std::function<uint32_t()> random_;
    uint32_t counter_ = 0x1234abcd;
};

}  // namespace mr
