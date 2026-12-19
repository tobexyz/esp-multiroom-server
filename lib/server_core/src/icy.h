// Icecast and Shoutcast streams carry the title of the song in the audio: after every {@code icy-metaint} bytes of audio comes one byte with the length of a block
// of metadata in units of 16 bytes (0: none) and the block ("StreamTitle='Artist - Song';"). The demultiplexer gives the audio on and keeps the title.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace mr {

class IcyDemux {
public:
    typedef std::function<void(const uint8_t*, size_t)> Sink;

    /// @param metaint the bytes of audio between two blocks; 0: the stream has no metadata and everything is audio
    explicit IcyDemux(size_t metaint) : metaint_(metaint), untilBlock_(metaint), state_(Audio), blockLeft_(0) {}

    void feed(const uint8_t* data, size_t len, const Sink& audio);

    const std::string& title() const { return title_; }
    /// True once after the title changed.
    bool takeTitleChanged() {
        bool c = changed_;
        changed_ = false;
        return c;
    }

    /// The title of a block of metadata ("" if it has none), cut to 200 bytes.
    static std::string titleOf(const std::string& block);

private:
    enum State { Audio, Length, Block };
    size_t metaint_;
    size_t untilBlock_;
    State state_;
    size_t blockLeft_;
    std::string block_;
    std::string title_;
    bool changed_ = false;
};

}  // namespace mr
