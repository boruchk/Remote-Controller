#include "wifi_manager.hpp"

#include <algorithm>
#include <cstring>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "sdkconfig.h"

#include "wall_clock.hpp"

namespace {

const char *TAG = "wifi";

constexpr uint64_t kRetryDelayUs = 3 * 1000 * 1000;

void copy_setting(uint8_t *dest, size_t size, const char *value)
{
    memcpy(dest, value, std::min(strlen(value), size));
}

void start_mdns()
{
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(CONFIG_REMOTE_HOSTNAME));
    ESP_ERROR_CHECK(mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0));
}

}  // namespace

bool WifiManager::start()
{
    if (strlen(CONFIG_REMOTE_WIFI_SSID) == 0) {
        ESP_LOGW(TAG, "No Wi-Fi network set. Run 'idf.py menuconfig' > Remote controller");
        return false;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(esp_netif_set_hostname(netif, CONFIG_REMOTE_HOSTNAME));

    const esp_timer_create_args_t timer_args = {
        .callback = [](void *) { esp_wifi_connect(); },
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "wifi_retry",
        .skip_unhandled_events = true,
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &retry_timer_));

    wall_clock::init();

    const wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_config));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &on_event, this));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &on_event, this));

    // The credentials come from the firmware, so don't keep a second copy in flash.
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    wifi_config_t config = {};
    copy_setting(config.sta.ssid, sizeof(config.sta.ssid), CONFIG_REMOTE_WIFI_SSID);
    copy_setting(config.sta.password, sizeof(config.sta.password), CONFIG_REMOTE_WIFI_PASSWORD);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    ESP_ERROR_CHECK(esp_wifi_start());

    // The device has mains power, so favour a responsive page over saving energy.
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    start_mdns();
    return true;
}

std::string WifiManager::ip() const
{
    const esp_ip4_addr_t address = {.addr = ip_};
    if (address.addr == 0) {
        return "";
    }
    char text[16];
    return esp_ip4addr_ntoa(&address, text, sizeof(text));
}

int WifiManager::rssi() const
{
    int rssi = 0;
    if (!connected() || esp_wifi_sta_get_rssi(&rssi) != ESP_OK) {
        return 0;
    }
    return rssi;
}

void WifiManager::on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    auto *self = static_cast<WifiManager *>(arg);

    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "Connecting to '%s'", CONFIG_REMOTE_WIFI_SSID);
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const auto *event = static_cast<wifi_event_sta_disconnected_t *>(data);
        self->ip_ = 0;
        ESP_LOGW(TAG, "Not connected (reason %u), retrying", event->reason);
        esp_timer_stop(self->retry_timer_);  // fails harmlessly if not running
        esp_timer_start_once(self->retry_timer_, kRetryDelayUs);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const auto *event = static_cast<ip_event_got_ip_t *>(data);
        self->ip_ = event->ip_info.ip.addr;
        ESP_LOGI(TAG, "Connected. Open http://%s.local or http://" IPSTR,
                 CONFIG_REMOTE_HOSTNAME, IP2STR(&event->ip_info.ip));
        wall_clock::sync();
    }
}
