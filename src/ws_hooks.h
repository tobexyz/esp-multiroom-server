// The socket side of a Sendspin connection that is shared by the link to a player (this server dials: a client of the WebSocket, its frames are masked) and the
// connection of a controller (it dials this server: a server of the WebSocket, its frames are not masked).
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <string>
#include <vector>

#include "server_session.h"
#include "ws.h"

class SocketHooks : public sp::SessionHooks {
public:
    SocketHooks(WiFiClient& client, bool masked) : client_(client), masked_(masked), failed_(false) {}

    void sendText(const std::string& text) override { frame(sp::kOpText, (const uint8_t*)text.data(), text.size()); }
    void sendBinary(const uint8_t* data, size_t len) override { frame(sp::kOpBinary, data, len); }
    int64_t nowMicros() override { return esp_timer_get_time(); }
    void randomBytes(uint8_t* out, size_t len) override { esp_fill_random(out, len); }

    void frame(uint8_t opcode, const uint8_t* data, size_t len) {
        // one buffer for all the frames of this connection (more than 4096 bytes: the PSRAM; a new vector of 4 KB for each chunk took the internal memory, and the socket held it while it was busy)
        if (frame_.capacity() < 4100) frame_.reserve(4100);
        if (masked_) {
            uint8_t mask[4];
            esp_fill_random(mask, 4);
            sp::wsFrameMaskedInto(frame_, opcode, data, len, mask);
        } else {
            sp::wsFrameInto(frame_, opcode, data, len);
        }
        write(frame_);
    }
    void writeRaw(const std::string& text) { write(std::vector<uint8_t>(text.begin(), text.end())); }
    bool failed() const { return failed_; }
    /// The time spent in the writes to the socket since the last call (for the measurement of a link).
    uint64_t takeWriteMicros() {
        uint64_t us = writeUs_;
        writeUs_ = 0;
        return us;
    }

private:
    void write(const std::vector<uint8_t>& bytes) {
        size_t off = 0;
        uint32_t started = millis();
        while (off < bytes.size() && !failed_) {
            uint64_t w0 = (uint64_t)esp_timer_get_time();
            size_t n = client_.write(bytes.data() + off, bytes.size() - off);
            writeUs_ += (uint64_t)esp_timer_get_time() - w0;
            if (n == 0) {
                if (millis() - started > 2000 || !client_.connected()) failed_ = true;  // the other side does not read
                delay(2);
            } else {
                off += n;
            }
        }
    }
    WiFiClient& client_;
    bool masked_;
    bool failed_;
    uint64_t writeUs_ = 0;
    std::vector<uint8_t> frame_;
};

/// Reads an HTTP head (a request or a response) up to the blank line. @return false on a timeout, a closed socket or too long a head; {@code rest} holds the bytes after it
inline bool readHttpHead(WiFiClient& client, std::string& head, std::string& rest) {
    uint32_t started = millis();
    head.clear();
    while (millis() - started < 5000 && client.connected()) {
        int avail = client.available();
        if (avail <= 0) {
            delay(5);
            continue;
        }
        uint8_t buf[256];
        int n = client.read(buf, avail < (int)sizeof(buf) ? avail : (int)sizeof(buf));
        if (n <= 0) continue;
        head.append((const char*)buf, (size_t)n);
        size_t end = head.find("\r\n\r\n");
        if (end != std::string::npos) {
            rest = head.substr(end + 4);
            head.resize(end + 4);
            return true;
        }
        if (head.size() > 4096) return false;
    }
    return false;
}
