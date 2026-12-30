#include "ac_controller.hpp"

#include "esp_timer.h"

namespace {

constexpr int64_t kSettleTimeUs = 400 * 1000;

}  // namespace

AcController::Snapshot AcController::snapshot() const
{
    const std::lock_guard lock(mutex_);
    return current_;
}

void AcController::request(const AcState &state)
{
    const std::lock_guard lock(mutex_);
    current_ = {.state = state, .known = true, .check = SignalCheck::None};
    pending_ = true;
    requested_us_ = esp_timer_get_time();
}

std::optional<AcState> AcController::take_due()
{
    const std::lock_guard lock(mutex_);
    if (!pending_ || esp_timer_get_time() - requested_us_ < kSettleTimeUs) {
        return std::nullopt;
    }
    pending_ = false;
    return current_.state;
}

void AcController::observe(const AcState &state)
{
    const std::lock_guard lock(mutex_);
    if (pending_) {
        return;  // a newer request is about to replace these settings anyway
    }
    current_ = {.state = state, .known = true, .check = SignalCheck::None};
}

void AcController::set_check(SignalCheck check)
{
    const std::lock_guard lock(mutex_);
    if (!pending_) {
        current_.check = check;
    }
}
