#include "ir_receiver.hpp"

#include "IRac.h"
#include "IRutils.h"

namespace {

// AC remotes send much longer messages than TV remotes, with longer pauses.
constexpr uint16_t kCaptureBufferSize = 1024;
constexpr uint8_t kEndOfMessageMs = 50;

// Unrecognised messages shorter than this are treated as noise.
constexpr uint16_t kMinUnknownSize = 12;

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

    return IrMessage{
        .summary = resultToHumanReadableBasic(&results_).c_str(),
        .ac_settings = IRAcUtils::resultAcToString(&results_).c_str(),
        .source_code = resultToSourceCode(&results_).c_str(),
        .overflow = results_.overflow,
    };
}
