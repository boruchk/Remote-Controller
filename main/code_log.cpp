#include "code_log.hpp"

#include <utility>

#include "esp_timer.h"

namespace {

// One AC message takes roughly 2 KB of RAM as text, so keep the list short.
constexpr size_t kMaxCodes = 8;

}  // namespace

void CodeLog::add(IrMessage message)
{
    const std::lock_guard lock(mutex_);
    if (codes_.size() == kMaxCodes) {
        codes_.pop_front();
    }
    codes_.push_back({++last_id_, esp_timer_get_time(), std::move(message)});
}

std::optional<LoggedCode> CodeLog::next_after(uint32_t id) const
{
    const std::lock_guard lock(mutex_);
    for (const auto &code : codes_) {
        if (code.id > id) {
            return code;
        }
    }
    return std::nullopt;
}
