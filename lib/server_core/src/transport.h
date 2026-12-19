// The AVTransport of the renderer as a state machine: what a control point may do when (SetAVTransportURI, Play, Pause, Stop), the UPnP error codes, the
// address and the metadata, and a counter that grows with every change (for the events). What plays is behind {@link Output}.
#pragma once
#include <cstdint>
#include <string>

#include "didl.h"
#include "upnp_desc.h"

namespace mr {

class Transport {
public:
    class Output {
    public:
        virtual ~Output() {}
        /// Starts the address. @return false if it cannot be started
        virtual bool play(const std::string& url, const std::string& title) = 0;
        virtual void pause() = 0;
        /// Goes on after a pause. @return false if that is not possible any more (the connection is gone): the track is started again
        virtual bool resume() = 0;
        virtual void stop() = 0;
    };
    enum class State { NoMedia, Stopped, Playing, Paused };

    explicit Transport(Output& output) : out_(output) {}

    // the actions of AVTransport: 0, or the UPnP error code
    int setUri(const std::string& uri, const std::string& metadata);
    int play(const std::string& speed);
    int pause();
    int stop();
    int seek() { return 710; }      // seek mode not supported
    int next() { return 701; }      // transition not available
    int previous() { return 701; }

    // what the output tells
    void onEnded();
    void onError(const std::string& text);

    State state() const { return state_; }
    const char* stateName() const;
    std::string status() const { return error_ ? "ERROR_OCCURRED" : "OK"; }
    const std::string& uri() const { return uri_; }
    const std::string& metadata() const { return metadata_; }
    const std::string& title() const { return title_; }
    const std::string& lastError() const { return errorText_; }
    /// The duration the metadata gave, -1 if none.
    int durationSeconds() const { return durationSeconds_; }
    std::string actions() const;
    AvtState avtState() const;
    /// Grows with every change that a control point could see.
    uint32_t version() const { return version_; }

private:
    void changed() { version_++; }

    Output& out_;
    State state_ = State::NoMedia;
    std::string uri_, metadata_, title_, errorText_;
    int durationSeconds_ = -1;
    bool error_ = false;
    uint32_t version_ = 1;
};

}  // namespace mr
