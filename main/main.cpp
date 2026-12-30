#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "ac_controller.hpp"
#include "ac_timer.hpp"
#include "button_store.hpp"
#include "code_log.hpp"
#include "google_home.hpp"
#include "ir_receiver.hpp"
#include "ir_sender.hpp"
#include "remote.hpp"
#include "web_server.hpp"
#include "wifi_manager.hpp"

static const char *TAG = "remote_controler";

static constexpr uint16_t kIrReceivePin = 26;
static constexpr gpio_num_t kIrSendPin = GPIO_NUM_25;

static void init_nvs()
{
    esp_err_t result = nvs_flash_init();
    if (result == ESP_ERR_NVS_NO_FREE_PAGES || result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(result);
}

extern "C" void app_main(void)
{
    static IrReceiver receiver(kIrReceivePin);
    static IrSender sender(kIrSendPin);
    static AcController ac;
    static AcTimer timer;
    static ButtonStore buttons;
    static CodeLog codes;
    static Remote remote(receiver, sender, ac, timer, buttons, codes);
    static WifiManager wifi;
    static GoogleHome google_home(ac);
    static WebServer web_server(wifi, codes, ac, timer, buttons, google_home);

    init_nvs();
    ac.load();
    timer.load();
    buttons.load();

    if (wifi.start()) {
        web_server.start();
    }

    sender.begin();
    receiver.begin();
    ESP_LOGI(TAG, "Listening for IR on GPIO %u", kIrReceivePin);
    ESP_LOGI(TAG, "Free memory: %lu bytes", static_cast<unsigned long>(esp_get_free_heap_size()));

    while (true) {
        remote.step();
        google_home.step(wifi.connected());
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
