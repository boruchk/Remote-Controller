#include <cstdio>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "ir_receiver.hpp"

static const char *TAG = "remote_controler";

static constexpr uint16_t kIrReceivePin = 26;

extern "C" void app_main(void)
{
    static IrReceiver receiver(kIrReceivePin);
    receiver.begin();
    ESP_LOGI(TAG, "Listening for IR on GPIO %u", kIrReceivePin);

    while (true) {
        if (const auto message = receiver.poll()) {
            if (message->overflow) {
                ESP_LOGW(TAG, "Message too long for the buffer; result is incomplete");
            }
            printf("%s\n", message->summary.c_str());
            if (!message->ac_settings.empty()) {
                printf("AC settings: %s\n", message->ac_settings.c_str());
            }
            printf("%s\n", message->source_code.c_str());
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
