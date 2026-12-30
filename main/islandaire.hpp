#pragma once

// The IR messages of Islandaire EZ-series air conditioners. The format is
// described in CLAUDE.md. Uses no ESP-IDF code, so it can be tested on a PC.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

enum class AcMode { Heat, Cool, Fan };
enum class AcFan { Low, Auto, High };

struct AcState {
    bool power = false;
    AcMode mode = AcMode::Cool;
    int temperature_f = 72;
    AcFan fan = AcFan::Auto;
    int timer_hours = 0;  // the AC's own timer, which switches the power; 0 when not used

    bool operator==(const AcState &) const = default;
};

std::string_view to_string(AcMode mode);
std::string_view to_string(AcFan fan);
std::optional<AcMode> parse_mode(std::string_view text);
std::optional<AcFan> parse_fan(std::string_view text);

namespace islandaire {

constexpr int kMinTemperatureF = 61;
constexpr int kMaxTemperatureF = 88;
constexpr int kMaxTimerHours = 12;
constexpr size_t kMessageSize = 14;

using Message = std::array<uint8_t, kMessageSize>;

// Out-of-range temperatures and timers are moved to the nearest allowed value.
Message encode(const AcState &state);

// Returns nullopt unless this is a valid message with a correct checksum.
std::optional<AcState> decode(std::span<const uint8_t> message);

// IR on and off times in microseconds, alternating and starting with on.
std::vector<uint16_t> to_timings(const Message &message);
std::optional<AcState> decode_timings(std::span<const uint16_t> timings);

std::string describe(const AcState &state);

}  // namespace islandaire
