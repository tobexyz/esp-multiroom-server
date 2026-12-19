#include "http.h"

#include <cctype>
#include <cstdlib>

namespace mr {

namespace {
const size_t kMaxHead = 8192;
const size_t kMaxUrl = 300;

std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}
}  // namespace

std::string HttpHead::header(const char* name) const {
    auto it = headers.find(name);
    return it == headers.end() ? std::string() : it->second;
}

bool HttpHead::chunked() const { return lower(header("transfer-encoding")).find("chunked") != std::string::npos; }

long long HttpHead::contentLength() const {
    std::string v = header("content-length");
    if (v.empty()) return -1;
    char* end = nullptr;
    long long n = strtoll(v.c_str(), &end, 10);
    return end != v.c_str() && n >= 0 ? n : -1;
}

size_t HttpHead::icyMetaint() const {
    std::string v = header("icy-metaint");
    if (v.empty()) return 0;
    char* end = nullptr;
    long n = strtol(v.c_str(), &end, 10);
    return end != v.c_str() && n > 0 && n <= 65536 ? (size_t)n : 0;
}

size_t HttpHeadParser::feed(const uint8_t* data, size_t len) {
    if (done_ || failed_) return 0;
    size_t used = 0;
    while (used < len) {
        buffer_ += (char)data[used++];
        size_t n = buffer_.size();
        if (n >= 4 && buffer_.compare(n - 4, 4, "\r\n\r\n") == 0) {
            if (!parseHead()) failed_ = true;
            else done_ = true;
            return used;
        }
        if (n > kMaxHead) {
            failed_ = true;
            return used;
        }
        // the first bytes must look like a status line: "HTTP/" or "ICY "
        if (n == 5 && buffer_ != "HTTP/" && buffer_.compare(0, 4, "ICY ") != 0) {
            failed_ = true;
            return used;
        }
    }
    return used;
}

bool HttpHeadParser::parseHead() {
    size_t eol = buffer_.find("\r\n");
    std::string status = buffer_.substr(0, eol);
    size_t sp = status.find(' ');
    if (sp == std::string::npos) return false;
    head_.status = atoi(status.c_str() + sp + 1);
    if (head_.status < 100 || head_.status > 599) return false;
    size_t sp2 = status.find(' ', sp + 1);
    head_.reason = sp2 == std::string::npos ? std::string() : status.substr(sp2 + 1);
    size_t pos = eol + 2;
    while (pos < buffer_.size()) {
        size_t end = buffer_.find("\r\n", pos);
        if (end == std::string::npos || end == pos) break;
        std::string line = buffer_.substr(pos, end - pos);
        pos = end + 2;
        size_t colon = line.find(':');
        if (colon == std::string::npos || colon == 0) continue;
        head_.headers[lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
    }
    return true;
}

void ChunkedDecoder::feed(const uint8_t* data, size_t len, const Sink& sink) {
    size_t i = 0;
    while (i < len && state_ != Done && state_ != Failed) {
        uint8_t c = data[i];
        switch (state_) {
            case Size:
                if (isxdigit(c)) {
                    int v = isdigit(c) ? c - '0' : (tolower(c) - 'a' + 10);
                    if (remaining_ > (UINT64_MAX >> 4)) state_ = Failed;
                    remaining_ = (remaining_ << 4) | (uint64_t)v;
                    sawDigit_ = true;
                    i++;
                } else if (sawDigit_ && c == ';') {
                    state_ = SizeExt;
                    i++;
                } else if (sawDigit_ && c == '\r') {
                    state_ = SizeLf;
                    i++;
                } else {
                    state_ = Failed;
                }
                break;
            case SizeExt:
                if (c == '\r') state_ = SizeLf;
                i++;
                break;
            case SizeLf:
                if (c != '\n') {
                    state_ = Failed;
                    break;
                }
                i++;
                sawDigit_ = false;
                state_ = remaining_ == 0 ? Trailer : Data;
                trailerLine_ = 0;
                break;
            case Data: {
                size_t n = len - i;
                if ((uint64_t)n > remaining_) n = (size_t)remaining_;
                if (n) sink(data + i, n);
                i += n;
                remaining_ -= n;
                if (remaining_ == 0) state_ = DataCr;
                break;
            }
            case DataCr:
                if (c != '\r') state_ = Failed;
                else state_ = DataLf;
                i++;
                break;
            case DataLf:
                if (c != '\n') state_ = Failed;
                else state_ = Size;
                i++;
                break;
            case Trailer:  // after the last chunk: header lines until an empty one
                if (c == '\r') {
                    i++;
                } else if (c == '\n') {
                    i++;
                    if (trailerLine_ == 0) state_ = Done;
                    trailerLine_ = 0;
                } else {
                    trailerLine_++;
                    i++;
                }
                break;
            default:
                break;
        }
    }
}

bool Url::parse(const std::string& text, std::string* why) {
    auto fail = [&](const char* reason) {
        if (why != nullptr) *why = reason;
        return false;
    };
    if (text.empty()) return fail("no address");
    if (text.size() > kMaxUrl) return fail("the address is too long");
    std::string t = text;
    bool https;
    if (lower(t.substr(0, 8)) == "https://") {
        https = true;
        t = t.substr(8);
    } else if (lower(t.substr(0, 7)) == "http://") {
        https = false;
        t = t.substr(7);
    } else {
        return fail("the address must start with http:// or https://");
    }
    size_t slash = t.find('/');
    std::string authority = slash == std::string::npos ? t : t.substr(0, slash);
    std::string p = slash == std::string::npos ? std::string("/") : t.substr(slash);
    if (authority.empty()) return fail("no host in the address");
    int portNumber = https ? 443 : 80;
    size_t colon = authority.rfind(':');
    std::string h = authority;
    if (colon != std::string::npos) {
        h = authority.substr(0, colon);
        std::string ps = authority.substr(colon + 1);
        if (ps.empty() || ps.size() > 5) return fail("bad port");
        for (char c : ps) {
            if (!isdigit((unsigned char)c)) return fail("bad port");
        }
        portNumber = atoi(ps.c_str());
        if (portNumber < 1 || portNumber > 65535) return fail("bad port");
    }
    if (h.empty()) return fail("no host in the address");
    for (char c : h) {
        if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_')) return fail("bad host name");
    }
    for (char c : p) {
        if ((unsigned char)c <= ' ' || (unsigned char)c == 0x7F) return fail("bad character in the address");
    }
    secure = https;
    host = h;
    port = portNumber;
    path = p;
    return true;
}

std::string Url::origin() const {
    std::string o = secure ? "https://" : "http://";
    o += host;
    if (port != (secure ? 443 : 80)) o += ":" + std::to_string(port);
    return o;
}

std::string Url::resolve(const std::string& ref) const {
    std::string r = ref;
    std::string low = lower(r.substr(0, 8));
    if (low.compare(0, 7, "http://") == 0 || low.compare(0, 8, "https://") == 0) return r;
    if (r.compare(0, 2, "//") == 0) return std::string(secure ? "https:" : "http:") + r;
    if (!r.empty() && r[0] == '/') return origin() + r;
    std::string dir = path.substr(0, path.find('?'));
    size_t slash = dir.rfind('/');
    dir = slash == std::string::npos ? std::string("/") : dir.substr(0, slash + 1);
    return origin() + dir + r;
}

}  // namespace mr
