#include "ac_timer.hpp"

#include <algorithm>
#include <cstring>
#include <span>

#include "esp_timer.h"

#include "storage.hpp"
#include "wall_clock.hpp"

namespace {

constexpr const char *kStorageKey = "timer";
constexpr int64_t kUsPerSecond = 1000 * 1000;

struct SavedTimer {
    int64_t end_time;  // seconds since 1970
    uint8_t turn_on;
    uint8_t from_remote;
    uint8_t unused[6];
};

}  // namespace

void AcTimer::load()
{
    const auto data = storage::load(kStorageKey);
    if (data.size() != sizeof(SavedTimer)) {
        return;
    }
    SavedTimer saved;
    memcpy(&saved, data.data(), sizeof(saved));

    const std::lock_guard lock(mutex_);
    timer_ = {
        .status = Status::WaitingForClock,
        .turn_on = saved.turn_on != 0,
        .from_remote = saved.from_remote != 0,
    };
    end_time_ = saved.end_time;
    saved_ = true;
}

AcTimer::Snapshot AcTimer::snapshot() const
{
    const std::lock_guard lock(mutex_);
    Snapshot result = timer_;
    if (result.status == Status::Running) {
        const int64_t left_us = std::max<int64_t>(end_uptime_us_ - esp_timer_get_time(), 0);
        result.remaining_s = (left_us + kUsPerSecond - 1) / kUsPerSecond;
    }
    return result;
}

void AcTimer::start(bool turn_on, int minutes, bool from_remote)
{
    const std::lock_guard lock(mutex_);
    clear();
    timer_ = {.status = Status::Running, .turn_on = turn_on, .from_remote = from_remote};
    end_uptime_us_ = esp_timer_get_time() + minutes * 60 * kUsPerSecond;
    save();
}

void AcTimer::cancel()
{
    const std::lock_guard lock(mutex_);
    clear();
}

bool AcTimer::cancel_from_remote()
{
    const std::lock_guard lock(mutex_);
    if (!timer_.from_remote) {
        return false;
    }
    clear();
    return true;
}

void AcTimer::take_over_from_remote()
{
    const std::lock_guard lock(mutex_);
    if (!timer_.from_remote) {
        return;
    }
    timer_.from_remote = false;
    saved_ = false;
    save();
}

std::optional<AcTimer::Snapshot> AcTimer::take_finished()
{
    const std::lock_guard lock(mutex_);

    if (timer_.status == Status::WaitingForClock) {
        const auto now = wall_clock::now();
        if (!now) {
            return std::nullopt;
        }
        const int64_t left_s = end_time_ - *now;
        // Acting this late could be a surprise. The AC runs its own timer, though,
        // so one from its remote has finished as usual.
        if (left_s <= 0 && !timer_.from_remote) {
            clear();
            timer_.status = Status::Missed;
            return std::nullopt;
        }
        timer_.status = Status::Running;
        end_uptime_us_ = esp_timer_get_time() + std::max<int64_t>(left_s, 0) * kUsPerSecond;
    }

    if (timer_.status != Status::Running) {
        return std::nullopt;
    }
    if (esp_timer_get_time() < end_uptime_us_) {
        save();
        return std::nullopt;
    }
    const Snapshot finished = timer_;
    clear();
    return finished;
}

void AcTimer::clear()
{
    if (saved_) {
        storage::erase(kStorageKey);
    }
    saved_ = false;
    timer_ = {};
}

// Does nothing if the timer is already saved or the time is not known yet.
void AcTimer::save()
{
    const auto now = wall_clock::now();
    if (saved_ || !now || timer_.status != Status::Running) {
        return;
    }
    const SavedTimer saved = {
        .end_time = *now + (end_uptime_us_ - esp_timer_get_time()) / kUsPerSecond,
        .turn_on = timer_.turn_on,
        .from_remote = timer_.from_remote,
        .unused = {},
    };
    storage::save(kStorageKey, {reinterpret_cast<const uint8_t *>(&saved), sizeof(saved)});
    saved_ = true;  // even if it failed, so that it is not tried again all the time
}
