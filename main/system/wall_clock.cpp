#include "wall_clock.hpp"

#include <ctime>

#include "esp_err.h"
#include "esp_netif_sntp.h"

namespace {

// The clock starts at 1970, so anything before 2026 means it has not been set.
constexpr int64_t kEarliestValidTime = 1767225600;

}  // namespace

void wall_clock::init()
{
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    config.start = false;
    config.wait_for_sync = false;
    ESP_ERROR_CHECK(esp_netif_sntp_init(&config));
}

void wall_clock::sync()
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_sntp_start());
}

std::optional<int64_t> wall_clock::now()
{
    const int64_t now = time(nullptr);
    return now >= kEarliestValidTime ? std::optional(now) : std::nullopt;
}
