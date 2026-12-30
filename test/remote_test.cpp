// Runs the IR loop on a PC with simulated hardware, flash and time:
//   g++ -std=c++23 -Itest/stubs -Imain test/remote_test.cpp main/remote.cpp main/ac_controller.cpp
//       main/ac_timer.cpp main/button_store.cpp main/code_log.cpp main/islandaire.cpp -o remote_test

#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "remote.hpp"
#include "storage.hpp"
#include "wall_clock.hpp"

namespace {

// The simulated world
int64_t uptime_us = 0;
int64_t real_time = 1800000000;
bool clock_known = true;
std::map<std::string, std::vector<uint8_t>> flash;
int flash_writes = 0;
std::vector<std::vector<uint16_t>> sent;  // everything the LED sent
std::optional<IrMessage> incoming;        // what the receiver reports next
bool receiver_sees_led = true;

int failures = 0;

void check(bool passed, const char *name)
{
    std::printf("%s  %s\n", passed ? "ok    " : "FAILED", name);
    failures += !passed;
}

IrMessage to_message(std::vector<uint16_t> timings)
{
    const auto ac = islandaire::decode_timings(timings);
    return {.summary = "", .ac_settings = "", .timings = std::move(timings), .overflow = false, .ac = ac};
}

struct Device {
    IrReceiver receiver{26};
    IrSender sender{GPIO_NUM_25};
    AcController ac;
    AcTimer timer;
    ButtonStore buttons;
    CodeLog codes;
    Remote remote{receiver, sender, ac, timer, buttons, codes};

    Device()
    {
        ac.load();
        timer.load();
        buttons.load();
    }

    void run(double seconds, int step_ms = 10)
    {
        const int64_t end = uptime_us + static_cast<int64_t>(seconds * 1000000);
        static int64_t partial_us = 0;
        while (uptime_us < end) {
            remote.step();
            uptime_us += step_ms * 1000;
            partial_us += step_ms * 1000;
            real_time += partial_us / 1000000;
            partial_us %= 1000000;
        }
    }

    void hear(const AcState &state)
    {
        incoming = to_message(islandaire::to_timings(islandaire::encode(state)));
        run(0.1);
    }

    AcState state() { return ac.snapshot().state; }
    AcTimer::Snapshot timer_now() { return timer.snapshot(); }
    size_t logged()
    {
        size_t count = 0;
        uint32_t id = 0;
        while (const auto code = codes.next_after(id)) {
            id = code->id;
            count++;
        }
        return count;
    }
};

std::unique_ptr<Device> power_cut(std::unique_ptr<Device> device, int64_t seconds, bool clock_after)
{
    device.reset();
    real_time += seconds;
    uptime_us = 0;
    clock_known = clock_after;
    incoming.reset();
    return std::make_unique<Device>();
}

std::unique_ptr<Device> fresh()
{
    flash.clear();
    sent.clear();
    incoming.reset();
    clock_known = receiver_sees_led = true;
    return std::make_unique<Device>();
}

std::optional<AcState> last_sent()
{
    return sent.empty() ? std::nullopt : islandaire::decode_timings(sent.back());
}

constexpr AcState kCooling = {.power = true, .mode = AcMode::Cool, .temperature_f = 70, .fan = AcFan::High};
using Status = AcTimer::Status;

void test_commands()
{
    auto d = fresh();
    check(!d->ac.snapshot().known, "settings start unknown");
    AcState state = kCooling;
    for (int i = 0; i < 5; i++) {
        state.temperature_f++;
        d->ac.request(state);
        d->run(0.1);
    }
    d->run(2);
    check(sent.size() == 1 && last_sent() == state, "quick changes become one command");
    check(d->ac.snapshot().check == SignalCheck::Seen && d->logged() == 0, "own signal is recognised");

    receiver_sees_led = false;
    d->ac.request(kCooling);
    d->run(2);
    check(d->ac.snapshot().check == SignalCheck::NotSeen, "missing signal is reported");

    const int writes = flash_writes;
    d->run(5);
    check(flash_writes == writes, "nothing is written to flash while idle");
    sent.clear();
    d = power_cut(std::move(d), 60, false);
    d->run(5);
    check(d->ac.snapshot().known && d->state() == kCooling && sent.empty(),
          "settings survive a power cut and nothing is sent");
}

void test_timer()
{
    auto d = fresh();
    d->ac.request(kCooling);
    d->run(2);
    d->timer.start(false, 60, false);
    d->run(3590, 100);
    check(sent.size() == 1 && d->timer_now().status == Status::Running, "timer waits");
    d->run(15);
    AcState off = kCooling;
    off.power = false;
    check(sent.size() == 2 && last_sent() == off && d->timer_now().status == Status::None &&
              !flash.contains("timer"),
          "timer turns the AC off once");

    d->timer.start(true, 30, false);
    d->run(1810, 100);
    check(sent.size() == 3 && last_sent() == kCooling, "timer turns the AC on with the last settings");

    d->timer.start(false, 30, false);
    AcState warmer = kCooling;
    warmer.temperature_f = 75;
    d->ac.request(warmer);
    d->run(2);
    check(d->timer_now().status == Status::Running, "timer continues when the temperature changes");
    d->ac.request(off);
    d->run(2);
    check(d->timer_now().status == Status::None, "turning the AC off by hand cancels the off timer");

    d->ac.request(kCooling);
    d->run(2);
    d->timer.start(false, 30, false);
    d->timer.cancel();
    const size_t count = sent.size();
    d->run(3600, 100);
    check(sent.size() == count && !flash.contains("timer"), "cancelled timer does nothing");
}

void test_timer_power_cut()
{
    auto d = fresh();
    d->ac.request(kCooling);
    d->run(2);
    d->timer.start(false, 60, false);
    d->run(600, 100);
    sent.clear();
    d = power_cut(std::move(d), 600, false);
    d->run(60);
    check(d->timer_now().status == Status::WaitingForClock && sent.empty(), "restored timer waits for the clock");
    clock_known = true;
    d->run(1);
    const auto left = d->timer_now().remaining_s;
    check(left > 3600 - 1265 && left < 3600 - 1255, "restored timer has the right time left");
    d->run(left + 2, 100);
    check(sent.size() == 1 && !last_sent()->power, "restored timer turns the AC off");

    d->ac.request(kCooling);
    d->run(2);
    d->timer.start(false, 60, false);
    d->run(1);
    sent.clear();
    d = power_cut(std::move(d), 7200, true);
    d->run(5);
    check(d->timer_now().status == Status::Missed && sent.empty() && !flash.contains("timer"),
          "timer that ran out without power sends nothing");
    d->timer.cancel();
    check(d->timer_now().status == Status::None, "missed notice can be dismissed");

    clock_known = false;
    d->timer.start(false, 1, false);
    d->run(30);
    check(!flash.contains("timer"), "timer is not saved while the time is unknown");
    clock_known = true;
    d->run(1);
    check(flash.contains("timer"), "timer is saved once the time is known");
    d->run(40);
    check(sent.size() == 1 && !last_sent()->power, "timer works without knowing the time at first");
}

void test_ac_remote()
{
    auto d = fresh();
    AcState with_timer = kCooling;
    with_timer.timer_hours = 2;
    d->hear(with_timer);
    auto timer = d->timer_now();
    check(d->state() == kCooling && d->logged() == 1, "settings are taken from the AC's remote");
    check(timer.status == Status::Running && timer.from_remote && !timer.turn_on && timer.remaining_s > 7190,
          "timer is taken from the AC's remote");
    d->run(7201, 100);
    check(!d->state().power && sent.empty(), "AC timer updates the settings without sending");

    AcState off_with_timer = with_timer;
    off_with_timer.power = false;
    d->hear(off_with_timer);
    check(!d->state().power && d->timer_now().turn_on, "timer set while the AC is off turns it on");
    d->run(7201, 100);
    check(d->state().power && sent.empty(), "and updates the settings when it runs out");

    d->hear(with_timer);
    d->hear(kCooling);
    check(d->timer_now().status == Status::None, "the AC's remote can clear its timer");

    d->hear(with_timer);
    d->run(3600, 100);
    AcState warmer = kCooling;
    warmer.temperature_f = 80;
    d->ac.request(warmer);
    d->run(2);
    timer = d->timer_now();
    check(timer.status == Status::Running && !timer.from_remote && last_sent() == warmer,
          "a command takes over the timer of the AC's remote");
    d->run(3600, 100);
    check(sent.size() == 2 && !last_sent()->power, "and turns the AC off in its place");

    d->hear(kCooling);
    d->timer.start(false, 30, false);
    d->hear(warmer);
    check(d->timer_now().status == Status::Running && d->state() == warmer,
          "our own timer continues when the AC's remote is used");
}

void test_buttons()
{
    auto d = fresh();
    std::vector<uint16_t> tv = {9000, 4500};
    for (int i = 0; i < 32; i++) {
        tv.push_back(560);
        tv.push_back(i % 3 ? 560 : 1690);
    }
    tv.push_back(560);
    using Result = ButtonStore::SaveResult;
    check(d->buttons.save("TV power", tv) == Result::Saved, "button is saved");
    check(d->buttons.save("", tv) == Result::BadName, "button without a name is refused");
    check(d->buttons.save("Held", std::vector<uint16_t>(601, 500)) == Result::SignalTooLong,
          "signal with too many parts is refused");
    check(d->buttons.save("Held", std::vector<uint16_t>(41, 40000)) == Result::SignalTooLong,
          "signal that lasts too long is refused");

    d = power_cut(std::move(d), 60, false);
    check(d->buttons.snapshot().buttons.size() == 1 && d->buttons.snapshot().buttons[0].name == "TV power",
          "button survives a power cut");
    for (int i = 0; i < 3; i++) {
        d->buttons.press(0);
    }
    d->run(3);
    check(sent.size() == 3 && sent[0] == tv && d->logged() == 0, "three presses send three signals");
    check(d->buttons.snapshot().check == SignalCheck::Seen, "button signal is recognised");

    const auto ac_off = islandaire::to_timings(islandaire::encode({.power = false}));
    d->hear(kCooling);
    d->buttons.save("AC off", ac_off);
    d->buttons.press(1);
    d->run(1);
    check(sent.back() == ac_off && !d->state().power, "saved AC button updates the AC settings");

    check(d->buttons.remove(0) && !d->buttons.press(0) && !d->buttons.remove(0), "button can be deleted");
    int saved = 0;
    while (saved < 100 && d->buttons.save("More", tv) == Result::Saved) {
        saved++;
    }
    check(saved == 23, "number of buttons is limited");
}

}  // namespace

// Stand-ins for the hardware and ESP-IDF
int64_t esp_timer_get_time() { return uptime_us; }
std::optional<int64_t> wall_clock::now() { return clock_known ? std::optional(real_time) : std::nullopt; }
bool storage::save(const char *key, std::span<const uint8_t> data)
{
    flash[key] = {data.begin(), data.end()};
    flash_writes++;
    return true;
}
std::vector<uint8_t> storage::load(const char *key) { return flash.contains(key) ? flash[key] : std::vector<uint8_t>{}; }
void storage::erase(const char *key) { flash.erase(key); }
bool storage::has_room_for(size_t) { return true; }
IrReceiver::IrReceiver(uint16_t) {}
std::optional<IrMessage> IrReceiver::poll() { return std::exchange(incoming, std::nullopt); }
esp_err_t IrSender::send(std::span<const uint16_t> timings)
{
    sent.emplace_back(timings.begin(), timings.end());
    if (receiver_sees_led) {
        auto received = sent.back();
        for (size_t i = 0; i < received.size(); i++) {
            received[i] += i % 2 ? 90 : -90;  // like the real receiver
        }
        incoming = to_message(received);
    }
    return ESP_OK;
}

int main()
{
    test_commands();
    test_timer();
    test_timer_power_cut();
    test_ac_remote();
    test_buttons();
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
