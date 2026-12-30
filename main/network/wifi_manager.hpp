#pragma once

#include <atomic>
#include <cstdint>
#include <string>

#include "esp_event.h"
#include "esp_timer.h"

// Joins the Wi-Fi network set in menuconfig and stays connected to it.
class WifiManager {
public:
    // Starts connecting in the background. Returns false if no network is
    // configured. NVS must already be initialised.
    bool start();

    bool connected() const { return ip_ != 0; }
    std::string ip() const;  // empty when not connected
    int rssi() const;        // signal strength in dBm, 0 when not connected

private:
    static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data);

    std::atomic<uint32_t> ip_{0};
    esp_timer_handle_t retry_timer_ = nullptr;
};
