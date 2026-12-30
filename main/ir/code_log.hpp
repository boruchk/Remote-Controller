#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

#include "ir_receiver.hpp"

struct LoggedCode {
    uint32_t id;         // counts up from 1 at every start
    int64_t received_us; // time since start
    IrMessage message;
};

// The most recently received codes, shared between the IR loop and the web server.
class CodeLog {
public:
    void add(IrMessage message);

    // Returns the oldest stored code newer than `id`, or nullopt if there is none.
    std::optional<LoggedCode> next_after(uint32_t id) const;

private:
    mutable std::mutex mutex_;
    std::deque<LoggedCode> codes_;
    uint32_t last_id_ = 0;
};
