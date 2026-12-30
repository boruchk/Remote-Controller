#include <cstdio>
#include <utility>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "ac_controller.hpp"
#include "code_log.hpp"
#include "ir_receiver.hpp"
#include "ir_sender.hpp"
#include "web_server.hpp"
#include "wifi_manager.hpp"

static const char *TAG = "remote_controler";

static constexpr uint16_t kIrReceivePin = 26;
static constexpr gpio_num_t kIrSendPin = GPIO_NUM_25;

// How long after sending a command our own receiver may still report it.
static constexpr int64_t kEchoWindowUs = 300 * 1000;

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
    static IrSender sender(kIrSendPin);
    static AcController ac;
    static CodeLog codes;
    static WifiManager wifi;
    static WebServer web_server(wifi, codes, ac);

    init_nvs();
    if (wifi.start()) {
        web_server.start();
    }

    sender.begin();
    receiver.begin();
    ESP_LOGI(TAG, "Listening for IR on GPIO %u", kIrReceivePin);
    ESP_LOGI(TAG, "Free memory: %lu bytes", static_cast<unsigned long>(esp_get_free_heap_size()));

    // The command we just sent, while we wait to hear it with our own receiver.
    std::optional<AcState> sent;
    int64_t sent_us = 0;

    while (true) {
        if (const auto state = ac.take_due()) {
            ESP_LOGI(TAG, "Sending %s", islandaire::describe(*state).c_str());
            if (sender.send(islandaire::to_timings(islandaire::encode(*state))) == ESP_OK) {
                sent = state;
                sent_us = esp_timer_get_time();
            }
        }

        if (auto message = receiver.poll()) {
            if (sent && message->ac == sent) {
                ac.set_check(SignalCheck::Seen);
                sent.reset();
            } else {
                if (message->ac) {
                    ac.observe(*message->ac);
                } else if (sent) {
                    ac.set_check(SignalCheck::Unclear);
                }
                sent.reset();
                print_message(*message);
                codes.add(std::move(*message));
            }
        } else if (sent && esp_timer_get_time() - sent_us > kEchoWindowUs) {
            ac.set_check(SignalCheck::NotSeen);
            sent.reset();
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
