#include "google_home.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "sinricpro.h"

namespace {

const char *TAG = "google_home";

// Sinric Pro accepts one event per second for each kind of setting.
constexpr int64_t kReportIntervalUs = 1100 * 1000;

// Sinric Pro's own names are in capitals. Google Home sends lower case, and has two
// more: fan only and on.
constexpr const char *kModeOff = "OFF";
constexpr const char *kModeOn = "on";
constexpr const char *kModeCool = "COOL";
constexpr const char *kModeHeat = "HEAT";
constexpr const char *kModeFan = "fan-only";

// Commands are in Celsius or Fahrenheit, depending on the scale set in the Sinric Pro
// account. The number shows which: the AC goes up to 31 C, and nobody asks for less than
// 50 F. Numbers in between are refused, as 32 could mean either hot or freezing.
constexpr double kHighestCelsius = 31.5;
constexpr int kLowestSensibleF = 50;
constexpr int kHighestSensibleF = 95;

// Whatever that scale is, Sinric Pro expects Celsius from us.
double to_celsius(int fahrenheit)
{
    return std::round((fahrenheit - 32) / 1.8 * 10) / 10;
}

int to_supported(int fahrenheit)
{
    return std::clamp(fahrenheit, islandaire::kMinTemperatureF, islandaire::kMaxTemperatureF);
}

const char *mode_name(const AcState &state)
{
    if (!state.power) {
        return kModeOff;
    }
    switch (state.mode) {
    case AcMode::Heat: return kModeHeat;
    case AcMode::Cool: return kModeCool;
    case AcMode::Fan: return kModeFan;
    }
    return kModeOff;
}

constexpr const char *kDeviceId = CONFIG_REMOTE_SINRIC_DEVICE_ID;
constexpr const char *kFanId = CONFIG_REMOTE_SINRIC_FAN_ID;

bool has_fan_device()
{
    return strlen(kFanId) > 0;
}

esp_err_t send_event(const char *device_id, const char *action, const char *name, cJSON *setting)
{
    cJSON *value = cJSON_CreateObject();
    cJSON_AddItemToObject(value, name, setting);
    return sinricpro_core_send_event(device_id, action, SINRICPRO_CAUSE_PHYSICAL_INTERACTION, value);
}

}  // namespace

GoogleHome::Status GoogleHome::status() const
{
    if (strlen(CONFIG_REMOTE_SINRIC_APP_KEY) == 0 || strlen(CONFIG_REMOTE_SINRIC_APP_SECRET) == 0 ||
        strlen(kDeviceId) == 0) {
        return Status::NotSetUp;
    }
    return sinricpro_is_connected() ? Status::Connected : Status::NotConnected;
}

void GoogleHome::step(bool network_up)
{
    const auto current = status();
    if (current == Status::NotSetUp) {
        return;
    }
    if (!started_ && network_up) {
        start();
        started_ = true;
    }
    if (current == Status::Connected) {
        report_next_change();
    } else {
        reported_ = {};  // changes may be missed from now on, so report everything again later
    }
}

void GoogleHome::start()
{
    const sinricpro_config_t config = {
        .app_key = CONFIG_REMOTE_SINRIC_APP_KEY,
        .app_secret = CONFIG_REMOTE_SINRIC_APP_SECRET,
        .auto_reconnect = true,
        .reconnect_interval_ms = 0,
        .heartbeat_interval_ms = 0,
    };
    ESP_ERROR_CHECK(sinricpro_init(&config));

    add_device(device_, kDeviceId);
    if (has_fan_device()) {
        add_device(fan_device_, kFanId);
    }

    // An unreachable server is not an error here: it keeps trying to connect.
    ESP_ERROR_CHECK_WITHOUT_ABORT(sinricpro_start());
}

void GoogleHome::add_device(sinricpro_device_t &device, const char *id)
{
    strncpy(device.device_id, id, sizeof(device.device_id) - 1);
    device.request_handler = [](const char *device_id, const char *action, const char *,
                                cJSON *value, cJSON *response, void *self) {
        const bool is_fan = strcmp(device_id, kFanId) == 0;
        return static_cast<GoogleHome *>(self)->handle(is_fan, action, value, response);
    };
    device.user_data = this;
    ESP_ERROR_CHECK_WITHOUT_ABORT(sinricpro_core_register_device(&device));
}

// Sends at most one event at a time, because of Sinric Pro's limit.
void GoogleHome::report_next_change()
{
    const auto ac = ac_.snapshot();
    const int64_t now = esp_timer_get_time();
    if (!ac.known || now - last_report_us_ < kReportIntervalUs) {
        return;
    }

    const auto &state = ac.state;
    const char *mode = mode_name(state);
    if (reported_.power != state.power) {
        if (send_event(kDeviceId, "setPowerState", "state",
                       cJSON_CreateString(state.power ? "On" : "Off")) == ESP_OK) {
            reported_.power = state.power;
        }
    } else if (reported_.mode != mode) {
        if (send_event(kDeviceId, "setThermostatMode", "thermostatMode",
                       cJSON_CreateString(mode)) == ESP_OK) {
            reported_.mode = mode;
        }
    } else if (reported_.temperature_f != state.temperature_f) {
        if (send_event(kDeviceId, "targetTemperature", "temperature",
                       cJSON_CreateNumber(to_celsius(state.temperature_f))) == ESP_OK) {
            reported_.temperature_f = state.temperature_f;
        }
    } else if (has_fan_device() && reported_.fan_power != state.power) {
        // The fan runs whenever the AC is on.
        if (send_event(kFanId, "setPowerState", "state",
                       cJSON_CreateString(state.power ? "On" : "Off")) == ESP_OK) {
            reported_.fan_power = state.power;
        }
    } else if (reported_.fan != state.fan) {
        if (send_event(has_fan_device() ? kFanId : kDeviceId, "setRangeValue", "rangeValue",
                       cJSON_CreateNumber(fan_number(state.fan))) == ESP_OK) {
            reported_.fan = state.fan;
        }
    } else {
        return;
    }
    last_report_us_ = now;
}

bool GoogleHome::handle(bool is_fan, std::string_view action, const cJSON *value, cJSON *response)
{
    bool accepted = false;
    if (action == "setPowerState") {
        accepted = is_fan ? set_fan_power(value, response) : set_power(value, response);
    } else if (action == "setThermostatMode") {
        accepted = set_mode(value, response);
    } else if (action == "targetTemperature") {
        accepted = set_temperature(value, response);
    } else if (action == "adjustTargetTemperature") {
        accepted = adjust_temperature(value, response);
    } else if (action == "setRangeValue") {
        accepted = set_fan(value, response);
    } else if (action == "adjustRangeValue") {
        accepted = adjust_fan(value, response);
    }

    char *text = cJSON_PrintUnformatted(value);
    ESP_LOGI(TAG, "%s%.*s %s: %s", is_fan ? "Fan " : "", static_cast<int>(action.size()),
             action.data(), text ? text : "", accepted ? "accepted" : "refused");
    cJSON_free(text);
    return accepted;
}

bool GoogleHome::set_power(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "state");
    if (!cJSON_IsString(item)) {
        return false;
    }
    auto state = ac_.snapshot().state;
    state.power = strcasecmp(item->valuestring, "on") == 0;
    ac_.request(state);
    cJSON_AddStringToObject(response, "state", state.power ? "On" : "Off");
    return true;
}

// On starts the AC in fan-only mode, unless it is already running. Off only works in
// that mode, so that it never stops the heating or cooling.
bool GoogleHome::set_fan_power(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "state");
    if (!cJSON_IsString(item)) {
        return false;
    }
    const bool on = strcasecmp(item->valuestring, "on") == 0;
    auto state = ac_.snapshot().state;
    if (!on && state.power && state.mode != AcMode::Fan) {
        return false;
    }
    if (on != state.power) {
        state.power = on;
        state.mode = AcMode::Fan;
        ac_.request(state);
    }
    cJSON_AddStringToObject(response, "state", on ? "On" : "Off");
    return true;
}

bool GoogleHome::set_mode(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "thermostatMode");
    if (!cJSON_IsString(item)) {
        return false;
    }
    const auto is = [item](const char *mode) { return strcasecmp(item->valuestring, mode) == 0; };

    auto state = ac_.snapshot().state;
    state.power = !is(kModeOff);
    if (is(kModeCool)) {
        state.mode = AcMode::Cool;
    } else if (is(kModeHeat)) {
        state.mode = AcMode::Heat;
    } else if (is(kModeFan)) {
        state.mode = AcMode::Fan;
    } else if (!is(kModeOff) && !is(kModeOn)) {
        return false;  // the AC has no such mode, for example auto
    }
    ac_.request(state);
    cJSON_AddStringToObject(response, "thermostatMode", item->valuestring);
    return true;
}

bool GoogleHome::set_temperature(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "temperature");
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    const bool in_fahrenheit = item->valuedouble > kHighestCelsius;
    const int fahrenheit =
        std::lround(in_fahrenheit ? item->valuedouble : item->valuedouble * 1.8 + 32);
    if (fahrenheit < kLowestSensibleF || fahrenheit > kHighestSensibleF) {
        return false;
    }
    asks_in_fahrenheit_ = in_fahrenheit;

    auto state = ac_.snapshot().state;
    state.temperature_f = to_supported(fahrenheit);
    ac_.request(state);
    cJSON_AddNumberToObject(response, "temperature", to_celsius(state.temperature_f));
    return true;
}

bool GoogleHome::adjust_temperature(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "temperature");
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    int change = std::lround(asks_in_fahrenheit_ ? item->valuedouble : item->valuedouble * 1.8);
    if (change == 0) {
        change = item->valuedouble < 0 ? -1 : 1;
    }
    auto state = ac_.snapshot().state;
    state.temperature_f = to_supported(state.temperature_f + change);
    ac_.request(state);
    cJSON_AddNumberToObject(response, "temperature", to_celsius(state.temperature_f));
    return true;
}

bool GoogleHome::set_fan(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "rangeValue");
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    // The range depends on the device's settings in the Sinric Pro portal.
    const int number = item->valueint;
    fan_in_percent_ = number > 3;
    const int level = number > 3 ? (number - 1) / 34 + 1 : number;

    auto state = ac_.snapshot().state;
    state.fan = level <= 1 ? AcFan::Low : level == 2 ? AcFan::Auto : AcFan::High;
    ac_.request(state);
    cJSON_AddNumberToObject(response, "rangeValue", number);
    return true;
}

// Moves one step up or down, however large the change is.
bool GoogleHome::adjust_fan(const cJSON *value, cJSON *response)
{
    const cJSON *item = cJSON_GetObjectItem(value, "rangeValueDelta");
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    auto state = ac_.snapshot().state;
    if (item->valueint > 0) {
        state.fan = state.fan == AcFan::Low ? AcFan::Auto : AcFan::High;
    } else {
        state.fan = state.fan == AcFan::High ? AcFan::Auto : AcFan::Low;
    }
    ac_.request(state);
    cJSON_AddNumberToObject(response, "rangeValue", fan_number(state.fan));
    return true;
}

int GoogleHome::fan_number(AcFan fan) const
{
    const int level = fan == AcFan::Low ? 1 : fan == AcFan::Auto ? 2 : 3;
    return fan_in_percent_ ? level * 100 / 3 : level;
}
