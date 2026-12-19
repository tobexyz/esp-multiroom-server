// What an HTTP/1.x client needs to read an audio stream: the head of the response (the status, the headers, the Shoutcast status line), the chunked
// transfer coding, and the split of a URL. Plain C++, no sockets: the owner gives the bytes it read.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace mr {

struct HttpHead {
    int status = 0;
    std::string reason;
    std::map<std::string, std::string> headers;  // the names in lower case

    std::string header(const char* lowerCaseName) const;
    std::string contentType() const { return header("content-type"); }
    std::string location() const { return header("location"); }
    bool chunked() const;
    /// The length of the body, -1 if the head names none.
    long long contentLength() const;
    /// {@code icy-metaint}: the number of audio bytes between two blocks of metadata, 0 if the stream has none.
    size_t icyMetaint() const;
    bool redirect() const { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }
};

class HttpHeadParser {
public:
    /// @return the number of bytes of {@code data} that belong to the head; when {@link #done()} the rest is the body
    size_t feed(const uint8_t* data, size_t len);
    bool done() const { return done_; }
    bool failed() const { return failed_; }
    const HttpHead& head() const { return head_; }

private:
    bool parseHead();
    std::string buffer_;
    HttpHead head_;
    bool done_ = false;
    bool failed_ = false;
};

/// The body of "Transfer-Encoding: chunked".
class ChunkedDecoder {
public:
    typedef std::function<void(const uint8_t*, size_t)> Sink;
    void feed(const uint8_t* data, size_t len, const Sink& sink);
    bool finished() const { return state_ == Done; }
    bool failed() const { return state_ == Failed; }

private:
    enum State { Size, SizeExt, SizeLf, Data, DataCr, DataLf, Trailer, Done, Failed };
    State state_ = Size;
    uint64_t remaining_ = 0;
    bool sawDigit_ = false;
    int trailerLine_ = 0;
};

/// An http:// URL.
struct Url {
    std::string host;
    int port = 80;
    std::string path = "/";
    bool secure = false;
    /// http:// or https:// ; @return false with the reason in {@code why}: another scheme, no host, a bad port, too long
    bool parse(const std::string& text, std::string* why = nullptr);
    /// "http://host:8000" (the port only when it is not the default of the scheme)
    std::string origin() const;
    /// The address that a playlist names relative to this one: absolute, "//host/path", "/path" or "path".
    std::string resolve(const std::string& reference) const;
};

}  // namespace mr
