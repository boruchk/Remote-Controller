#pragma once

#include <cstdint>
#include <mutex>
#include <optional>

#include "islandaire.hpp"

// Whether our own receiver picked up the last command we sent.
enum class SignalCheck { None, Seen, Unclear, NotSeen };

// Holds the AC's settings as far as we know them; the AC never reports back.
// Every change goes through here, whoever makes it. Safe to use from any task.
class AcController {
public:
    struct Snapshot {
        AcState state;
        bool known = false;  // false until a command has been sent or heard
        SignalCheck check = SignalCheck::None;
    };

    Snapshot snapshot() const;

    // Asks for new settings. They are sent shortly afterwards by the IR loop.
    void request(const AcState &state);

    // Returns the settings to send now, if any. Waits for a short pause between
    // requests, so that several quick changes become one command.
    std::optional<AcState> take_due();

    // Records settings heard from the AC's own remote.
    void observe(const AcState &state);

    void set_check(SignalCheck check);

private:
    mutable std::mutex mutex_;
    Snapshot current_;
    bool pending_ = false;
    int64_t requested_us_ = 0;
};
