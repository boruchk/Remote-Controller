#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

#include "islandaire.hpp"
#include "signal_check.hpp"

// Holds the AC's settings as far as we know them; the AC never reports back.
// They are kept in flash, without the timer, which AcTimer looks after.
// Every change goes through here, whoever makes it. Safe to use from any task.
class AcController {
public:
    struct Snapshot {
        AcState state;
        bool known = false;  // false until a command has ever been sent or heard
        SignalCheck check = SignalCheck::None;
    };

    // Restores the settings from before the last restart. Sends nothing.
    void load();
    void save_if_changed();

    Snapshot snapshot() const;

    // Asks for new settings. They are sent shortly afterwards by the IR loop.
    void request(const AcState &state);

    // Returns the settings to send now, if any. Waits for a short pause between
    // requests, so that several quick changes become one command.
    std::optional<AcState> take_due();

    // Records settings the AC got in another way, such as from its own remote.
    void observe(const AcState &state);

    void set_check(SignalCheck check);

private:
    mutable std::mutex mutex_;
    Snapshot current_;
    std::optional<AcState> saved_;
    bool pending_ = false;
    int64_t requested_us_ = 0;
};
