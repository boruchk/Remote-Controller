#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "signal_check.hpp"

// Buttons recorded from other remotes, kept in flash. Pressing one queues it for
// the IR loop to send. Safe to use from any task.
class ButtonStore {
public:
    struct Button {
        int id;
        std::string name;
    };

    struct Snapshot {
        std::vector<Button> buttons;
        SignalCheck check = SignalCheck::None;  // for the last button sent
    };

    enum class SaveResult { Saved, BadName, SignalTooLong, Full };

    void load();

    Snapshot snapshot() const;

    // `timings` are IR on and off times in microseconds, starting with on.
    SaveResult save(const std::string &name, std::span<const uint16_t> timings);
    bool remove(int id);

    // Returns false if there is no such button or too many are waiting.
    bool press(int id);

    // Returns the timings of the next pressed button, if any.
    std::optional<std::vector<uint16_t>> take_pressed();

    void set_check(SignalCheck check);

private:
    bool exists(int id) const;

    mutable std::mutex mutex_;
    Snapshot current_;
    std::deque<int> pressed_;
};
