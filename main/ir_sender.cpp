#include "ir_sender.hpp"

#include <vector>

#include "esp_check.h"

namespace {

const char *TAG = "ir_sender";

constexpr uint32_t kResolutionHz = 1000 * 1000;  // 1 tick = 1 microsecond
constexpr uint32_t kCarrierHz = 38000;
constexpr float kCarrierDuty = 0.33;
constexpr int kSendTimeoutMs = 1000;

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
    std::vector<rmt_symbol_word_t> symbols((timings.size() + 1) / 2);
    for (size_t i = 0; i < symbols.size(); i++) {
        symbols[i].level0 = 1;
        symbols[i].duration0 = timings[i * 2];
        symbols[i].level1 = 0;
        // A zero duration marks the end, for signals that finish with an on time.
        symbols[i].duration1 = i * 2 + 1 < timings.size() ? timings[i * 2 + 1] : 0;
    }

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
