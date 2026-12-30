#include "storage.hpp"

#include <memory>

#include "esp_log.h"
#include "nvs.h"
#include "nvs_handle.hpp"

namespace {

const char *TAG = "storage";

constexpr const char *kNamespace = "remote";

// NVS stores data in entries of 32 bytes, plus a few for bookkeeping.
constexpr size_t kEntrySize = 32;
constexpr size_t kReservedEntries = 80;

}  // namespace

bool storage::save(const char *key, std::span<const uint8_t> data)
{
    esp_err_t result;
    const auto handle = nvs::open_nvs_handle(kNamespace, NVS_READWRITE, &result);
    if (result == ESP_OK) {
        result = handle->set_blob(key, data.data(), data.size());
    }
    if (result == ESP_OK) {
        result = handle->commit();
    }
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Could not save '%s': %s", key, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

std::vector<uint8_t> storage::load(const char *key)
{
    esp_err_t result;
    const auto handle = nvs::open_nvs_handle(kNamespace, NVS_READONLY, &result);
    size_t size = 0;
    if (result != ESP_OK || handle->get_item_size(nvs::ItemType::BLOB, key, size) != ESP_OK) {
        return {};
    }
    std::vector<uint8_t> data(size);
    if (handle->get_blob(key, data.data(), data.size()) != ESP_OK) {
        return {};
    }
    return data;
}

void storage::erase(const char *key)
{
    esp_err_t result;
    const auto handle = nvs::open_nvs_handle(kNamespace, NVS_READWRITE, &result);
    if (result == ESP_OK) {
        result = handle->erase_item(key);
    }
    if (result == ESP_OK) {
        result = handle->commit();
    }
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGE(TAG, "Could not erase '%s': %s", key, esp_err_to_name(result));
    }
}

bool storage::has_room_for(size_t size)
{
    nvs_stats_t stats;
    return nvs_get_stats(nullptr, &stats) == ESP_OK &&
           stats.available_entries >= size / kEntrySize + kReservedEntries;
}
