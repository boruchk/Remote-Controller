#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "IRrecv.h"
#include "islandaire.hpp"

// One received IR message.
struct IrMessage {
    std::string summary;            // protocol, code and bit count
    std::string ac_settings;        // empty unless it is a supported AC protocol
    std::vector<uint16_t> timings;  // on and off times in microseconds, for replaying it
    bool overflow;                  // message was longer than the capture buffer
    std::optional<AcState> ac;      // set when it is a message for our AC
};

// Reads IR remotes through a 38 kHz demodulating receiver (e.g. VS1838B).
class IrReceiver {
public:
    explicit IrReceiver(uint16_t pin);

    void begin();

    // Returns the next message, or nullopt if none has arrived. Never blocks.
    std::optional<IrMessage> poll();

private:
    IRrecv receiver_;
    decode_results results_;
};
