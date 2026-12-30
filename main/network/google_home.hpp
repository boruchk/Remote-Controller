#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>

#include "cJSON.h"
#include "sinricpro_device_internal.h"

#include "ac_controller.hpp"

// Lets Google Home control the AC, through a device on Sinric Pro. A "Window AC"
// there offers cool and fan only, and a "Thermostat" offers cool and heat. Both use
// the same commands. A second, optional "Fan" device controls the AC's fan.
//
// This handles the commands itself instead of using the component's window AC code,
// which does not understand the mode names that Google Home sends.
class GoogleHome {
public:
    enum class Status { NotSetUp, NotConnected, Connected };

    explicit GoogleHome(AcController &ac) : ac_(ac) {}

    // Safe to use from any task.
    Status status() const;

    // Call this regularly. Connects once the network is up, then keeps Google Home
    // informed of changes made elsewhere.
    void step(bool network_up);

private:
    // What Google Home was last told. Empty when it has to be told again.
    struct Reported {
        std::optional<bool> power;
        std::optional<std::string_view> mode;
        std::optional<int> temperature_f;
        std::optional<bool> fan_power;
        std::optional<AcFan> fan;
    };

    void start();
    void add_device(sinricpro_device_t &device, const char *id);
    void report_next_change();

    // These run on Sinric Pro's task. They return whether the command was accepted and
    // add what was really set to the response.
    bool handle(bool is_fan, std::string_view action, const cJSON *value, cJSON *response);
    bool set_power(const cJSON *value, cJSON *response);
    bool set_fan_power(const cJSON *value, cJSON *response);
    bool set_mode(const cJSON *value, cJSON *response);
    bool set_temperature(const cJSON *value, cJSON *response);
    bool adjust_temperature(const cJSON *value, cJSON *response);
    bool set_fan(const cJSON *value, cJSON *response);
    bool adjust_fan(const cJSON *value, cJSON *response);

    int fan_number(AcFan fan) const;

    AcController &ac_;
    sinricpro_device_t device_ = {};
    sinricpro_device_t fan_device_ = {};
    std::atomic<bool> fan_in_percent_ = false;  // otherwise levels 1 to 3
    std::atomic<bool> asks_in_fahrenheit_ = false;
    bool started_ = false;
    Reported reported_;
    int64_t last_report_us_ = 0;
};
