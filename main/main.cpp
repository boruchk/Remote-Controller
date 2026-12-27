#include <cstdio>
#include <utility>

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "code_log.hpp"
#include "ir_receiver.hpp"
#include "web_server.hpp"
#include "wifi_manager.hpp"

static const char *TAG = "remote_controler";

static constexpr uint16_t kIrReceivePin = 26;

static void init_nvs()
{
    esp_err_t result = nvs_flash_init();
    if (result == ESP_ERR_NVS_NO_FREE_PAGES || result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(result);
}

static void print_message(const IrMessage &message)
{
    if (message.overflow) {
        ESP_LOGW(TAG, "Message too long for the buffer; result is incomplete");
    }
    printf("%s\n", message.summary.c_str());
    if (!message.ac_settings.empty()) {
        printf("AC settings: %s\n", message.ac_settings.c_str());
    }
    printf("%s\n", message.source_code.c_str());
}

extern "C" void app_main(void)
{
    static IrReceiver receiver(kIrReceivePin);
    static CodeLog codes;
    static WifiManager wifi;
    static WebServer web_server(wifi, codes);

    init_nvs();
    if (wifi.start()) {
        web_server.start();
    }

    receiver.begin();
    ESP_LOGI(TAG, "Listening for IR on GPIO %u", kIrReceivePin);
    ESP_LOGI(TAG, "Free memory: %lu bytes", static_cast<unsigned long>(esp_get_free_heap_size()));

    while (true) {
        if (auto message = receiver.poll()) {
            print_message(*message);
            codes.add(std::move(*message));
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
