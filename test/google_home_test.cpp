// Checks the Google Home commands and reports with a simulated Sinric Pro. Add
// -DCONFIG_REMOTE_SINRIC_FAN_ID='""' to check it without a fan device. Needs the
// components that the first firmware build downloads.
//   gcc -c managed_components/espressif__cjson/cJSON/cJSON.c -o cJSON.o
//   g++ -std=c++23 -Itest/stubs -Imain/ac -Imain/ir -Imain/network -Imain/system -Imanaged_components/espressif__cjson/cJSON
//       -Imanaged_components/sinricpro__esp-idf/include
//       -Imanaged_components/sinricpro__esp-idf/src/core -include test/stubs/sdkconfig.h
//       test/google_home_test.cpp main/network/google_home.cpp main/ac/ac_controller.cpp
//       main/ac/islandaire.cpp cJSON.o -o google_home_test

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "google_home.hpp"
#include "sdkconfig.h"
#include "sinricpro.h"
#include "storage.hpp"

namespace {

int64_t uptime_us = 5000000;
bool connected = false;
int starts = 0;
std::vector<std::string> events;
std::vector<int64_t> event_times;
std::map<std::string, sinricpro_device_t *> devices;
const bool has_fan = std::string(CONFIG_REMOTE_SINRIC_FAN_ID) != "";
std::string response;

int failures = 0;

void check(bool passed, const std::string &name)
{
    std::printf("%s  %s\n", passed ? "ok    " : "FAILED", name.c_str());
    failures += !passed;
}

std::string to_text(cJSON *json)
{
    char *text = cJSON_PrintUnformatted(json);
    std::string result = text;
    cJSON_free(text);
    cJSON_Delete(json);
    return result;
}

// Returns whether the command was accepted.
bool command(const char *action, const std::string &value, const std::string &id = "device")
{
    cJSON *request = cJSON_Parse(value.c_str());
    cJSON *answer = cJSON_CreateObject();
    const bool accepted = devices[id]->request_handler(id.c_str(), action, nullptr, request, answer, devices[id]->user_data);
    cJSON_Delete(request);
    response = to_text(answer);
    return accepted;
}

bool set_mode(const std::string &mode) { return command("setThermostatMode", R"({"thermostatMode":")" + mode + "\"}"); }
bool set_temperature(double value) { return command("targetTemperature", "{\"temperature\":" + std::to_string(value) + "}"); }
bool adjust_temperature(double value) { return command("adjustTargetTemperature", "{\"temperature\":" + std::to_string(value) + "}"); }
bool set_fan(int value) { return command("setRangeValue", "{\"rangeValue\":" + std::to_string(value) + "}"); }

}  // namespace

// Stand-ins for ESP-IDF, flash and Sinric Pro
int64_t esp_timer_get_time() { return uptime_us; }
bool storage::save(const char *, std::span<const uint8_t>) { return true; }
std::vector<uint8_t> storage::load(const char *) { return {}; }
void storage::erase(const char *) {}
bool sinricpro_is_connected() { return connected; }
esp_err_t sinricpro_init(const sinricpro_config_t *) { return ESP_OK; }
esp_err_t sinricpro_start() { starts++; return ESP_OK; }
esp_err_t sinricpro_core_register_device(sinricpro_device_t *registered) { devices[registered->device_id] = registered; return ESP_OK; }
esp_err_t sinricpro_core_send_event(const char *id, const char *action, const char *, cJSON *value)
{
    events.push_back((std::string(id) == "fan" ? "fan: " : "") + std::string(action) + " " + to_text(value));
    event_times.push_back(uptime_us);
    return ESP_OK;
}

int main()
{
    AcController ac;
    GoogleHome google(ac);
    const auto run = [&](double seconds) {
        for (int i = 0; i < seconds * 100; i++, uptime_us += 10000) {
            google.step(true);
            ac.take_due();
        }
    };
    const auto state = [&] { return ac.snapshot().state; };

    google.step(false);
    check(starts == 0, "waits for the network");
    run(1);
    check(starts == 1 && google.status() == GoogleHome::Status::NotConnected, "starts once");
    connected = true;
    run(5);
    check(events.empty(), "unknown settings are not reported");

    ac.request({.power = true, .mode = AcMode::Fan, .temperature_f = 80, .fan = AcFan::High});
    run(8);
    std::vector<std::string> expected = {R"(setPowerState {"state":"On"})",
                                         R"(setThermostatMode {"thermostatMode":"fan-only"})",
                                         R"(targetTemperature {"temperature":26.7})"};
    if (has_fan) {
        expected.push_back(R"(fan: setPowerState {"state":"On"})");
        expected.push_back(R"(fan: setRangeValue {"rangeValue":3})");
    } else {
        expected.push_back(R"(setRangeValue {"rangeValue":3})");
    }
    check(events == expected && devices.size() == (has_fan ? 2 : 1), "settings are reported");
    bool spaced = true;
    for (size_t i = 1; i < event_times.size(); i++) {
        spaced &= event_times[i] - event_times[i - 1] >= 1000000;
    }
    check(spaced, "reports are at least a second apart");
    events.clear();
    ac.request({.power = true, .mode = AcMode::Heat, .temperature_f = 80, .fan = AcFan::High});
    run(5);
    ac.request({.power = false, .mode = AcMode::Heat, .temperature_f = 80, .fan = AcFan::High});
    run(5);
    std::vector<std::string> changes = {R"(setThermostatMode {"thermostatMode":"HEAT"})",
                                        R"(setPowerState {"state":"Off"})",
                                        R"(setThermostatMode {"thermostatMode":"OFF"})"};
    if (has_fan) {
        changes.push_back(R"(fan: setPowerState {"state":"Off"})");
    }
    check(events == changes,
          "mode and power changes are reported");
    events.clear();
    run(10);
    check(events.empty(), "nothing is reported without changes");
    connected = false;
    run(1);
    connected = true;
    run(8);
    check(events.size() == expected.size(), "everything is reported again after reconnecting");

    // The commands from the board's log on 2026-12-30, which used to be refused
    check(set_temperature(72.0) && state().temperature_f == 72 && response == R"({"temperature":22.2})", "logged: temperature 72.0");
    check(set_temperature(59) && state().temperature_f == 61 && response == R"({"temperature":16.1})", "logged: temperature 59 becomes the lowest supported");
    check(set_mode("cool") && state().power && state().mode == AcMode::Cool && response == R"({"thermostatMode":"cool"})", "logged: mode cool");
    check(set_mode("fan-only") && state().power && state().mode == AcMode::Fan, "logged: mode fan-only");
    check(set_mode("off") && !state().power && state().mode == AcMode::Fan, "logged: mode off");

    check(set_mode("on") && state().power && state().mode == AcMode::Fan, "mode on keeps the last mode");
    check(set_mode("heat") && state().mode == AcMode::Heat, "mode heat");
    check(set_mode("COOL") && state().mode == AcMode::Cool, "mode in capitals");
    const auto before = state();
    check(!set_mode("auto") && !set_mode("heatcool") && state() == before, "auto is refused and changes nothing");

    bool all = true;
    for (int f = islandaire::kMinTemperatureF; f <= islandaire::kMaxTemperatureF; f++) {
        all &= set_temperature(f) && state().temperature_f == f;
        all &= set_temperature((f - 32) / 1.8) && state().temperature_f == f;
    }
    check(all, "every temperature works in Fahrenheit and Celsius");
    all = true;
    for (int f = islandaire::kMinTemperatureF; f <= islandaire::kMaxTemperatureF; f++) {
        ac.observe({.power = true, .temperature_f = f});
        set_temperature(f);
        const double shown = std::stod(response.substr(response.find(':') + 1)) * 1.8 + 32;
        all &= std::lround(shown) == f;
    }
    check(all, "every temperature is shown correctly in Fahrenheit");
    check(set_temperature(10) && state().temperature_f == 61 && set_temperature(95) && state().temperature_f == 88,
          "temperatures just outside the range become the nearest supported");
    check(!set_temperature(0) && !set_temperature(32) && !set_temperature(49) && !set_temperature(156) &&
              state().temperature_f == 88,
          "senseless and ambiguous temperatures are refused");
    check(set_temperature(80) && adjust_temperature(-2) && state().temperature_f == 78 && response == R"({"temperature":25.6})",
          "adjusting in Fahrenheit");
    check(set_temperature(25) && adjust_temperature(-2) && state().temperature_f == 73, "adjusting in Celsius");
    check(adjust_temperature(50) && state().temperature_f == 88, "adjusting stops at the maximum");

    check(command("setPowerState", R"({"state":"Off"})") && !state().power && response == R"({"state":"Off"})", "power off");
    check(command("setPowerState", R"({"state":"On"})") && state().power, "power on");

    check(set_fan(1) && state().fan == AcFan::Low, "fan level 1 is low");
    check(set_fan(2) && state().fan == AcFan::Auto, "fan level 2 is auto");
    check(set_fan(3) && state().fan == AcFan::High && response == R"({"rangeValue":3})", "fan level 3 is high");
    check(command("adjustRangeValue", R"({"rangeValueDelta":-1})") && state().fan == AcFan::Auto && response == R"({"rangeValue":2})", "fan one step down");
    check(set_fan(30) && state().fan == AcFan::Low && set_fan(50) && state().fan == AcFan::Auto && set_fan(100) && state().fan == AcFan::High,
          "fan speed in percent");
    check(command("adjustRangeValue", R"({"rangeValueDelta":-10})") && response == R"({"rangeValue":66})", "replies in percent when asked in percent");

    if (has_fan) {
        const auto fan_power = [](bool on) { return command("setPowerState", on ? R"({"state":"On"})" : R"({"state":"Off"})", "fan"); };
        ac.request({.power = true, .mode = AcMode::Heat, .temperature_f = 70});
        const auto heating = state();
        check(fan_power(true) && state() == heating, "fan on changes nothing while heating");
        check(!fan_power(false) && state() == heating, "fan off is refused while heating");
        check(command("setRangeValue", R"({"rangeValue":3})", "fan") && state().fan == AcFan::High && state().mode == AcMode::Heat, "fan speed keeps the mode");
        set_mode("off");
        check(fan_power(false) && !state().power && state().mode == AcMode::Heat, "fan off changes nothing while the AC is off");
        check(fan_power(true) && state().power && state().mode == AcMode::Fan, "fan on starts fan-only mode");
        check(fan_power(false) && !state().power, "fan off ends fan-only mode");
    }

    check(!command("setMute", R"({"mute":true})") && !command("targetTemperature", "{}") && !command("setThermostatMode", "null"),
          "unknown and broken commands are refused");

    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
