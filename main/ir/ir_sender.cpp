#include "ir_sender.hpp"

#include <vector>

#include "esp_check.h"

namespace {

const char *TAG = "ir_sender";

constexpr uint32_t kResolutionHz = 1000 * 1000;  // 1 tick = 1 microsecond
constexpr uint32_t kCarrierHz = 38000;
constexpr float kCarrierDuty = 0.33;
constexpr int kSendTimeoutMs = 1500;
constexpr uint16_t kMaxDuration = 32767;  // the hardware has 15 bits for each time

// Each symbol holds two times. Times that are too long are split in parts.
std::vector<rmt_symbol_word_t> to_symbols(std::span<const uint16_t> timings)
{
    std::vector<rmt_symbol_word_t> symbols;
    symbols.reserve(timings.size() / 2 + 2);
    bool first_half = true;
    const auto add = [&](bool on, uint16_t duration) {
        if (first_half) {
            // The second time stays 0 if nothing follows, which marks the end.
            rmt_symbol_word_t symbol = {};
            symbol.level0 = on;
            symbol.duration0 = duration;
            symbols.push_back(symbol);
        } else {
            symbols.back().level1 = on;
            symbols.back().duration1 = duration;
        }
        first_half = !first_half;
    };

    for (size_t i = 0; i < timings.size(); i++) {
        const bool on = i % 2 == 0;
        uint16_t left = timings[i];
        for (; left > kMaxDuration; left -= kMaxDuration) {
            add(on, kMaxDuration);
        }
        add(on, left);
    }
    return symbols;
}

}  // namespace

void IrSender::begin()
{
    rmt_tx_channel_config_t channel_config = {};
    channel_config.gpio_num = pin_;
    channel_config.clk_src = RMT_CLK_SRC_DEFAULT;
    channel_config.resolution_hz = kResolutionHz;
    channel_config.mem_block_symbols = 64;
    channel_config.trans_queue_depth = 1;
    ESP_ERROR_CHECK(rmt_new_tx_channel(&channel_config, &channel_));

    rmt_carrier_config_t carrier_config = {};
    carrier_config.frequency_hz = kCarrierHz;
    carrier_config.duty_cycle = kCarrierDuty;
    ESP_ERROR_CHECK(rmt_apply_carrier(channel_, &carrier_config));

    const rmt_copy_encoder_config_t encoder_config = {};
    ESP_ERROR_CHECK(rmt_new_copy_encoder(&encoder_config, &encoder_));
    ESP_ERROR_CHECK(rmt_enable(channel_));
}

esp_err_t IrSender::send(std::span<const uint16_t> timings)
{
    const auto symbols = to_symbols(timings);
    const rmt_transmit_config_t transmit_config = {};
    ESP_RETURN_ON_ERROR(rmt_transmit(channel_, encoder_, symbols.data(),
                                     symbols.size() * sizeof(symbols[0]), &transmit_config),
                        TAG, "Could not start sending");

    // `symbols` must stay valid until the hardware is finished with it.
    const esp_err_t result = rmt_tx_wait_all_done(channel_, kSendTimeoutMs);
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Sending did not finish: %s", esp_err_to_name(result));
        rmt_disable(channel_);  // stops the hardware from reading `symbols`
        rmt_enable(channel_);
    }
    return result;
}
