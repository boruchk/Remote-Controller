#include "ir_receiver.hpp"

#include <utility>
#include <vector>

#include "IRac.h"
#include "IRutils.h"

namespace {

// AC remotes send much longer messages than TV remotes, with longer pauses.
constexpr uint16_t kCaptureBufferSize = 1024;
constexpr uint8_t kEndOfMessageMs = 50;

// Unrecognised messages shorter than this are treated as noise.
constexpr uint16_t kMinUnknownSize = 12;

std::vector<uint16_t> read_timings(const decode_results &results)
{
    std::vector<uint16_t> timings;
    timings.reserve(results.rawlen);
    for (uint16_t i = kStartOffset; i < results.rawlen; i++) {
        timings.push_back(results.rawbuf[i] * kRawTick);
    }
    return timings;
}

}  // namespace

IrReceiver::IrReceiver(uint16_t pin)
    : receiver_(pin, kCaptureBufferSize, kEndOfMessageMs, true)
{
}

void IrReceiver::begin()
{
#if DECODE_HASH
    receiver_.setUnknownThreshold(kMinUnknownSize);
#endif
    receiver_.enableIRIn();
}

std::optional<IrMessage> IrReceiver::poll()
{
    if (!receiver_.decode(&results_)) {
        return std::nullopt;
    }

    auto timings = read_timings(results_);

    // The library does not know our AC's protocol and reports it as another brand.
    const auto ac = islandaire::decode_timings(timings);
    return IrMessage{
        .summary = resultToHumanReadableBasic(&results_).c_str(),
        .ac_settings = ac ? islandaire::describe(*ac)
                          : IRAcUtils::resultAcToString(&results_).c_str(),
        .timings = std::move(timings),
        .overflow = results_.overflow,
        .ac = ac,
    };
}
