#pragma once

#include <cstdint>
#include <span>

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"

// Sends IR signals through an LED. The RMT hardware does all the timing, so
// Wi-Fi and other work cannot distort the signal.
class IrSender {
public:
    explicit IrSender(gpio_num_t pin) : pin_(pin) {}

    void begin();

    // Sends on and off times in microseconds (each at most 32767), alternating
    // and starting with on. Returns once the whole signal has been sent.
    esp_err_t send(std::span<const uint16_t> timings);

private:
    gpio_num_t pin_;
    rmt_channel_handle_t channel_ = nullptr;
    rmt_encoder_handle_t encoder_ = nullptr;
};
