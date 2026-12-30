#include "remote.hpp"

#include <cstdio>
#include <cstdlib>
#include <utility>

#include "esp_log.h"
#include "esp_timer.h"

namespace {

const char *TAG = "remote";

// How long after sending a signal our own receiver may still report it.
constexpr int64_t kEchoWindowUs = 300 * 1000;

// Receivers stretch and shrink pulses by up to about this much.
constexpr int kTimingToleranceUs = 300;

bool similar(std::span<const uint16_t> a, std::span<const uint16_t> b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); i++) {
        if (std::abs(a[i] - b[i]) > kTimingToleranceUs) {
            return false;
        }
    }
    return true;
}

void print_message(const IrMessage &message)
{
    if (message.overflow) {
        ESP_LOGW(TAG, "Message too long for the buffer; result is incomplete");
    }
    printf("%s\n", message.summary.c_str());
    if (!message.ac_settings.empty()) {
        printf("AC settings: %s\n", message.ac_settings.c_str());
    }
    printf("Raw timings (%u):", static_cast<unsigned>(message.timings.size()));
    for (const auto timing : message.timings) {
        printf(" %u", timing);
    }
    printf("\n\n");
}

}  // namespace

void Remote::step()
{
    run_timer();
    if (!sent_) {
        send_next();
    }
    receive();
    if (!sent_) {
        ac_.save_if_changed();  // writing to flash could disturb a signal being received
    }
}

void Remote::run_timer()
{
    if (const auto finished = timer_.take_finished()) {
        AcState state = ac_.snapshot().state;
        state.power = finished->turn_on;
        ESP_LOGI(TAG, "Timer finished: %s", islandaire::describe(state).c_str());
        if (finished->from_remote) {
            ac_.observe(state);  // the AC did this by itself
        } else {
            ac_.request(state);
        }
        return;
    }

    // Someone already did what the timer was going to do.
    const auto timer = timer_.snapshot();
    const auto ac = ac_.snapshot();
    if (timer.status == AcTimer::Status::Running && ac.known && ac.state.power == timer.turn_on) {
        timer_.cancel();
    }
}

void Remote::send_next()
{
    if (const auto state = ac_.take_due()) {
        ESP_LOGI(TAG, "Sending %s", islandaire::describe(*state).c_str());
        timer_.take_over_from_remote();
        send(islandaire::to_timings(islandaire::encode(*state)), false);
    } else if (auto timings = buttons_.take_pressed()) {
        ESP_LOGI(TAG, "Sending a saved button");
        if (const auto ac = islandaire::decode_timings(*timings)) {
            record_ac(*ac);
        }
        send(std::move(*timings), true);
    }
}

void Remote::send(std::vector<uint16_t> timings, bool is_button)
{
    const esp_err_t result = sender_.send(timings);
    const auto ac = islandaire::decode_timings(timings);
    Sent sent = {
        .timings = std::move(timings),
        .ac = ac,
        .is_button = is_button,
        .sent_us = esp_timer_get_time(),
    };
    if (result == ESP_OK) {
        sent_ = std::move(sent);
    } else {
        report_check(sent, SignalCheck::NotSeen);
    }
}

void Remote::receive()
{
    auto message = receiver_.poll();
    if (!message) {
        if (sent_ && esp_timer_get_time() - sent_->sent_us > kEchoWindowUs) {
            report_check(*sent_, SignalCheck::NotSeen);
            sent_.reset();
        }
        return;
    }

    const auto sent = std::exchange(sent_, std::nullopt);
    if (sent && (sent->ac ? message->ac == sent->ac : similar(message->timings, sent->timings))) {
        report_check(*sent, SignalCheck::Seen);
        return;
    }
    if (message->ac) {
        record_ac(*message->ac);
    } else if (sent) {
        report_check(*sent, SignalCheck::Unclear);
    }
    print_message(*message);
    codes_.add(std::move(*message));
}

// Takes over settings that reached the AC in another way than through AcController.
void Remote::record_ac(const AcState &state)
{
    ac_.observe(state);
    if (state.timer_hours > 0) {
        timer_.start(!state.power, state.timer_hours * 60, true);
    } else {
        timer_.cancel_from_remote();
    }
}

void Remote::report_check(const Sent &sent, SignalCheck check)
{
    if (sent.is_button) {
        buttons_.set_check(check);
    } else {
        ac_.set_check(check);
    }
}
