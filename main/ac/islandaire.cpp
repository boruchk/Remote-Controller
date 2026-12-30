#include "islandaire.hpp"

#include <algorithm>
#include <numeric>

std::string_view to_string(AcMode mode)
{
    switch (mode) {
    case AcMode::Heat: return "heat";
    case AcMode::Cool: return "cool";
    case AcMode::Fan: return "fan";
    }
    return "";
}

std::string_view to_string(AcFan fan)
{
    switch (fan) {
    case AcFan::Low: return "low";
    case AcFan::Auto: return "auto";
    case AcFan::High: return "high";
    }
    return "";
}

std::optional<AcMode> parse_mode(std::string_view text)
{
    for (const auto mode : {AcMode::Heat, AcMode::Cool, AcMode::Fan}) {
        if (text == to_string(mode)) {
            return mode;
        }
    }
    return std::nullopt;
}

std::optional<AcFan> parse_fan(std::string_view text)
{
    for (const auto fan : {AcFan::Low, AcFan::Auto, AcFan::High}) {
        if (text == to_string(fan)) {
            return fan;
        }
    }
    return std::nullopt;
}

namespace islandaire {
namespace {

constexpr size_t kPreambleSize = 5;
constexpr uint8_t kPreamble = 0x22;

// Byte 5
constexpr uint8_t kFlagsBase = 0x20;
constexpr uint8_t kPowerFlag = 0x04;
constexpr uint8_t kOffTimerFlag = 0x08;
constexpr uint8_t kOnTimerFlag = 0x10;

// Byte 6
constexpr uint8_t kModeHeat = 0x01;
constexpr uint8_t kModeCool = 0x03;
constexpr uint8_t kModeFan = 0x04;

// Byte 8
constexpr uint8_t kFanLow = 0x02;
constexpr uint8_t kFanAuto = 0x06;
constexpr uint8_t kFanAutoOther = 0x00;  // used by the remotes of other Islandaire units
constexpr uint8_t kFanHigh = 0x04;
constexpr uint8_t kFanTimerFlag = 0x40;

// Times in microseconds, as measured on an Islandaire remote by the ESPHome project.
constexpr uint16_t kHeaderMark = 3608;
constexpr uint16_t kHeaderSpace = 1520;
constexpr uint16_t kBitMark = 560;
constexpr uint16_t kOneSpace = 1208;
constexpr uint16_t kZeroSpace = 408;

// Header, a mark and a space for each bit, and a closing mark
constexpr size_t kTimingCount = 2 + kMessageSize * 8 * 2 + 1;

// Receivers stretch and shrink pulses, so accept a wide range. The preamble
// and checksum reject anything that is not really one of these messages.
constexpr uint16_t kOneSpaceThreshold = 800;

bool between(uint16_t value, uint16_t low, uint16_t high)
{
    return value >= low && value <= high;
}

uint8_t checksum(std::span<const uint8_t> message)
{
    return std::accumulate(message.begin(), message.begin() + kMessageSize - 1, 0) & 0xFF;
}

}  // namespace

Message encode(const AcState &state)
{
    const int timer = std::clamp(state.timer_hours, 0, kMaxTimerHours);

    Message message = {};
    std::fill_n(message.begin(), kPreambleSize, kPreamble);

    const uint8_t timer_flag = state.power ? kOffTimerFlag : kOnTimerFlag;
    message[5] = kFlagsBase | (state.power ? kPowerFlag : 0) | (timer ? timer_flag : 0);

    switch (state.mode) {
    case AcMode::Heat: message[6] = kModeHeat; break;
    case AcMode::Cool: message[6] = kModeCool; break;
    case AcMode::Fan: message[6] = kModeFan; break;
    }

    message[7] = std::clamp(state.temperature_f, kMinTemperatureF, kMaxTemperatureF);

    switch (state.fan) {
    case AcFan::Low: message[8] = kFanLow; break;
    case AcFan::Auto: message[8] = kFanAuto; break;
    case AcFan::High: message[8] = kFanHigh; break;
    }
    message[8] |= timer ? kFanTimerFlag : 0;

    message[10] = timer;
    message[kMessageSize - 1] = checksum(message);
    return message;
}

std::optional<AcState> decode(std::span<const uint8_t> message)
{
    if (message.size() != kMessageSize || message[kMessageSize - 1] != checksum(message) ||
        !std::all_of(message.begin(), message.begin() + kPreambleSize,
                     [](uint8_t byte) { return byte == kPreamble; })) {
        return std::nullopt;
    }

    AcState state;
    state.power = message[5] & kPowerFlag;

    switch (message[6]) {
    case kModeHeat: state.mode = AcMode::Heat; break;
    case kModeCool: state.mode = AcMode::Cool; break;
    case kModeFan: state.mode = AcMode::Fan; break;
    default: return std::nullopt;
    }

    state.temperature_f = message[7];
    if (state.temperature_f < kMinTemperatureF || state.temperature_f > kMaxTemperatureF) {
        return std::nullopt;
    }

    switch (message[8] & ~kFanTimerFlag) {
    case kFanLow: state.fan = AcFan::Low; break;
    case kFanAuto:
    case kFanAutoOther: state.fan = AcFan::Auto; break;
    case kFanHigh: state.fan = AcFan::High; break;
    default: return std::nullopt;
    }

    state.timer_hours = (message[5] & (kOffTimerFlag | kOnTimerFlag)) ? message[10] : 0;
    return state;
}

std::vector<uint16_t> to_timings(const Message &message)
{
    std::vector<uint16_t> timings;
    timings.reserve(kTimingCount);
    timings.insert(timings.end(), {kHeaderMark, kHeaderSpace});
    for (const uint8_t byte : message) {
        for (int bit = 0; bit < 8; bit++) {
            timings.push_back(kBitMark);
            timings.push_back((byte >> bit) & 1 ? kOneSpace : kZeroSpace);
        }
    }
    timings.push_back(kBitMark);
    return timings;
}

std::optional<AcState> decode_timings(std::span<const uint16_t> timings)
{
    if (timings.size() != kTimingCount || !between(timings[0], 2500, 4800) ||
        !between(timings[1], 1000, 2300)) {
        return std::nullopt;
    }

    Message message = {};
    for (size_t bit = 0; bit < kMessageSize * 8; bit++) {
        const uint16_t mark = timings[2 + bit * 2];
        const uint16_t space = timings[3 + bit * 2];
        if (!between(mark, 200, 1000) || !between(space, 150, 1900)) {
            return std::nullopt;
        }
        if (space > kOneSpaceThreshold) {
            message[bit / 8] |= 1 << (bit % 8);
        }
    }
    return decode(message);
}

std::string describe(const AcState &state)
{
    std::string text = "Islandaire: ";
    text += state.power ? "on" : "off";
    text.append(", ").append(to_string(state.mode));
    text += ", " + std::to_string(state.temperature_f) + " F, fan ";
    text += to_string(state.fan);
    if (state.timer_hours) {
        text += ", timer " + std::to_string(state.timer_hours) + " h";
    }
    return text;
}

}  // namespace islandaire
