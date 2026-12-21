// How long a link to a player waits before it dials again: two seconds, then twice as long after each attempt that did not work, at most sixteen. A connection that was good
// for something (the player became active), a new address of the player and a player that is not in the group any more begin again at two seconds.
#pragma once

namespace mr {

class Backoff {
public:
    static constexpr int kFirstSeconds = 2;
    static constexpr int kMaxSeconds = 16;

    /// The wait before the next attempt, in seconds; the one after it is twice as long.
    int nextWaitSeconds() {
        int w = wait_;
        wait_ = wait_ * 2 > kMaxSeconds ? kMaxSeconds : wait_ * 2;
        return w;
    }
    /// A device that connected but asks for no role this server serves (a visualizer, a display) is not a player: it is tried again every five minutes, the steps of the
    /// wait of a player that failed are not used up by it.
    static constexpr int kNotAPlayerSeconds = 300;
    int nextWaitSeconds(bool notAPlayer) { return notAPlayer ? kNotAPlayerSeconds : nextWaitSeconds(); }
    void reset() { wait_ = kFirstSeconds; }

private:
    int wait_ = kFirstSeconds;
};

}  // namespace mr
