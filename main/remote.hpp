#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "ac_controller.hpp"
#include "ac_timer.hpp"
#include "button_store.hpp"
#include "code_log.hpp"
#include "ir_receiver.hpp"
#include "ir_sender.hpp"
#include "signal_check.hpp"

// The IR side of the device: sends what was asked for, listens to remotes, and
// runs the timer. Everything here happens on one task, so signals never overlap.
class Remote {
public:
    Remote(IrReceiver &receiver, IrSender &sender, AcController &ac, AcTimer &timer,
           ButtonStore &buttons, CodeLog &codes)
        : receiver_(receiver), sender_(sender), ac_(ac), timer_(timer), buttons_(buttons),
          codes_(codes)
    {
    }

    // Call this every few milliseconds.
    void step();

private:
    // A signal we just sent, while we wait to hear it with our own receiver.
    struct Sent {
        std::vector<uint16_t> timings;
        std::optional<AcState> ac;  // set when it is a message for our AC
        bool is_button;
        int64_t sent_us;
    };

    void run_timer();
    void send_next();
    void send(std::vector<uint16_t> timings, bool is_button);
    void receive();
    void record_ac(const AcState &state);
    void report_check(const Sent &sent, SignalCheck check);

    IrReceiver &receiver_;
    IrSender &sender_;
    AcController &ac_;
    AcTimer &timer_;
    ButtonStore &buttons_;
    CodeLog &codes_;
    std::optional<Sent> sent_;
};
