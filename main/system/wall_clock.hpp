#pragma once

#include <cstdint>
#include <optional>

// The time of day, fetched from the internet. The chip forgets it when it loses power.
namespace wall_clock {

// Prepares fetching the time. Call sync() once the network is up.
void init();
void sync();

// Seconds since 1970 (UTC), or nullopt while the time is not known yet.
std::optional<int64_t> now();

}  // namespace wall_clock
