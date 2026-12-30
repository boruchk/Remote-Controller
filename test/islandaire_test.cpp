// Checks the Islandaire messages against captures of the real remote. Runs on a PC:
//   g++ -std=c++23 -Imain/ac test/islandaire_test.cpp main/ac/islandaire.cpp -o islandaire_test

#include <cstdio>
#include <string>

#include "islandaire.hpp"

namespace {

int failures = 0;

void check(bool passed, const std::string &name)
{
    if (!passed) {
        std::printf("FAILED: %s\n", name.c_str());
        failures++;
    }
}

islandaire::Message from_hex(const std::string &hex)
{
    islandaire::Message message = {};
    for (size_t i = 0; i < message.size(); i++) {
        message[i] = std::stoi(hex.substr(i * 2, 2), nullptr, 16);
    }
    return message;
}

struct Capture {
    const char *hex;
    AcState state;
};

const Capture kCaptures[] = {
    {"222222222224014506000000001A", {true, AcMode::Heat, 69, AcFan::Auto, 0}},
    {"2222222222240145040000000018", {true, AcMode::Heat, 69, AcFan::High, 0}},
    {"22222222222C013D440001000059", {true, AcMode::Heat, 61, AcFan::High, 1}},
    {"22222222222C013D44000200005A", {true, AcMode::Heat, 61, AcFan::High, 2}},
    {"22222222222C013D44000B000063", {true, AcMode::Heat, 61, AcFan::High, 11}},
    {"22222222222C013D44000C000064", {true, AcMode::Heat, 61, AcFan::High, 12}},
    {"222222222230013D44000100005D", {false, AcMode::Heat, 61, AcFan::High, 1}},
    {"222222222230013D44000200005E", {false, AcMode::Heat, 61, AcFan::High, 2}},
    {"222222222230013D44000300005F", {false, AcMode::Heat, 61, AcFan::High, 3}},
    {"222222222230013D44000C000068", {false, AcMode::Heat, 61, AcFan::High, 12}},
};

// The first capture above, as timed by the receiver.
const uint16_t kReceivedTimings[] = {
    3496, 1726, 414, 478, 414, 1342, 440, 450, 416, 476, 416, 474, 392, 1368, 414, 478, 442,
    494, 442, 450, 416, 1342, 416, 476, 390, 500, 414, 476, 416, 1344, 440, 450, 414, 522,
    392, 502, 436, 1324, 412, 478, 414, 476, 442, 448, 416, 1344, 420, 472, 416, 520, 442,
    448, 442, 1318, 440, 450, 444, 448, 442, 450, 416, 1342, 444, 448, 416, 520, 414, 476,
    444, 1314, 442, 448, 390, 500, 442, 450, 442, 1316, 442, 450, 444, 492, 442, 450, 440,
    452, 390, 1368, 442, 450, 442, 450, 444, 1316, 440, 450, 390, 554, 414, 1344, 442, 450,
    442, 450, 410, 480, 440, 450, 440, 452, 440, 452, 412, 522, 442, 1316, 414, 478, 416,
    1342, 416, 476, 442, 448, 416, 476, 442, 1316, 440, 494, 416, 476, 438, 1320, 440, 1316,
    414, 478, 442, 450, 416, 476, 440, 450, 440, 496, 440, 452, 422, 470, 414, 476, 416,
    476, 414, 478, 414, 478, 414, 478, 414, 522, 414, 476, 414, 478, 390, 500, 392, 502,
    390, 502, 412, 480, 390, 502, 390, 546, 390, 502, 390, 502, 390, 502, 414, 478, 390,
    502, 412, 478, 390, 502, 390, 546, 388, 502, 414, 478, 414, 482, 410, 478, 414, 478,
    414, 478, 412, 480, 412, 522, 414, 478, 412, 1344, 412, 478, 412, 1346, 412, 1344, 412,
    480, 412, 478, 414, 488, 414,
};

}  // namespace

int main()
{
    for (const auto &[hex, state] : kCaptures) {
        check(islandaire::encode(state) == from_hex(hex), std::string("encode ") + hex);
        check(islandaire::decode(from_hex(hex)) == state, std::string("decode ") + hex);
    }

    // Hold is read as an ordinary message.
    check(islandaire::decode(from_hex("2222222222250145040000000019")) == kCaptures[1].state,
          "decode hold");

    check(islandaire::decode_timings(kReceivedTimings) == kCaptures[0].state, "decode received timings");

    // Every possible setting survives being sent and received.
    int combinations = 0;
    for (const bool power : {false, true}) {
        for (const auto mode : {AcMode::Heat, AcMode::Cool, AcMode::Fan}) {
            for (const auto fan : {AcFan::Low, AcFan::Auto, AcFan::High}) {
                for (int temperature = islandaire::kMinTemperatureF;
                     temperature <= islandaire::kMaxTemperatureF; temperature++) {
                    for (int timer = 0; timer <= islandaire::kMaxTimerHours; timer++) {
                        const AcState state = {power, mode, temperature, fan, timer};
                        const auto timings = islandaire::to_timings(islandaire::encode(state));
                        check(islandaire::decode_timings(timings) == state,
                              "round trip " + islandaire::describe(state));
                        combinations++;
                    }
                }
            }
        }
    }

    // Any single wrong bit is rejected.
    for (size_t bit = 0; bit < islandaire::kMessageSize * 8; bit++) {
        auto message = from_hex(kCaptures[0].hex);
        message[bit / 8] ^= 1 << (bit % 8);
        check(!islandaire::decode(message), "reject wrong bit " + std::to_string(bit));
    }

    auto timings = islandaire::to_timings(from_hex(kCaptures[0].hex));
    timings.pop_back();
    check(!islandaire::decode_timings(timings), "reject incomplete signal");
    check(!islandaire::decode_timings({}), "reject empty signal");

    std::printf("%d combinations tested, %d failures\n", combinations, failures);
    return failures ? 1 : 0;
}
