#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

// Turns the AC on or off after a while. There is one timer at a time. It is
// saved, so it continues after a power cut. Safe to use from any task.
class AcTimer {
public:
    enum class Status {
        None,
        Running,
        WaitingForClock,  // restored after a restart, but the time is not known yet
        Missed,           // ran out while the device had no power
    };

    struct Snapshot {
        Status status = Status::None;
        bool turn_on = false;      // what happens at the end
        bool from_remote = false;  // set on the AC's own remote, so the AC acts by itself
        int64_t remaining_s = 0;   // only while running
    };

    // Restores the timer saved before the last restart.
    void load();

    Snapshot snapshot() const;

    void start(bool turn_on, int minutes, bool from_remote);
    void cancel();

    // Cancels the timer only if it was set on the AC's remote. Returns whether it was.
    bool cancel_from_remote();

    // Our commands clear the AC's own timer, so from then on we have to do its work.
    void take_over_from_remote();

    // Call this regularly. Returns the timer once, when it has run out.
    std::optional<Snapshot> take_finished();

private:
    void clear();
    void save();

    mutable std::mutex mutex_;
    Snapshot timer_;
    int64_t end_uptime_us_ = 0;
    int64_t end_time_ = 0;  // seconds since 1970, only while waiting for the clock
    bool saved_ = false;
};
