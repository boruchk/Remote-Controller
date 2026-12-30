# CLAUDE.md

Guidance for Claude Code when working in this project. The rules in `../Claude_Rules.md` also apply (plan before writing code, work in a git branch).

## Use case

An ESP32-based universal remote control. Goals, in order:

1. **Read IR codes:** receive the signals from an ordinary IR remote and display the decoded codes, initially through the serial monitor.
2. **Send IR codes:** transmit those codes so the device can act as the remote.
3. **Control it remotely:** over Wi-Fi from a web page first, then through Google Home.

It must be able to control an air conditioner, not just TV-type remotes. AC remotes generally send their full state (power, mode, temperature, fan) in every message, so the device has to build messages, not only replay recordings.

## Status and plan

1. **Read codes:** working. Read the AC remote with the VS1838B receiver.
2. **Wi-Fi and web page:** working. Shows device status and received codes.
3. **Send codes and basic AC controls:** working, tested on the real AC on 2026-12-30. The web page sets power, mode, temperature and fan speed. After sending, the device checks whether its own receiver saw the signal and shows the result.
4. **Saved settings, timer and saved buttons:** the timer is tested on the board. The AC settings, one timer and up to 24 buttons are kept in NVS. A button is made from a received code on the web page.
5. **Google Home:** on the `google-home` branch. Connects, and power and fan speed work. So do mode and temperature commands. The fix for the temperature Google Home shows is not tested on the board.

Check firmware size after every build and free memory (on the web page) after every step; RAM is the tighter limit.

## Decisions

Agreed on 2026-12-26:

- **Language:** C++ on ESP-IDF v6.1.1. No Python on the device.
- **Reading IR:** `jorgecis/irremoteidf` (an ESP-IDF port of IRremoteESP8266).
- **Sending IR:** the ESP32's RMT hardware (`IrSender`), decided on 2026-12-30. The library times its signals in software, which Wi-Fi can disturb.
- **AC settings:** `AcController` is the only path to the AC, for the web page, Google Home and the AC's own remote. The AC never reports back, so the settings are what was last sent or heard.
- **Timer:** decided on 2026-12-30. The ESP32 runs it (`AcTimer`), because the AC's built-in timer cannot be read back. After a power cut it needs the time from `pool.ntp.org` to continue. If it ran out without power, nothing is sent. A timer set on the AC's own remote is shown too. The AC runs that one itself, until a command from us clears it and the ESP32 takes over.
- **Hold** is left out.
- **Saved buttons** replay the received timings at 38 kHz, whatever the protocol.
- **Wi-Fi control:** a web page served by `esp_http_server`, built before Google Home. No password, home network only.
- **Google Home:** a Sinric Pro device, through the `sinricpro/esp-idf` component (`GoogleHome`). Matter (as a thermostat) is a possible later upgrade; the user has a Nest Mini, which works as a Matter hub.
  - We handle its raw commands ourselves. The component's window AC code does not understand the lower-case mode names from Google Home (`cool`, `fan-only`, `off`). This uses the component's internal functions, so its version is fixed at 1.3.0.
  - Commands use the temperature scale set in the Sinric Pro account (Fahrenheit was seen on the board). Reports must be in Celsius: 69 was shown as 156 F. Google Home shows a room temperature of 32 F, because the board has no temperature sensor.
  - For Google Home, the "Window AC" type offers cool, fan only and off, and the "Thermostat" type offers heat, cool and off. The code works with either. Auto is refused.
  - Google Home does not show fan speed for a "Thermostat", even from a custom template with Range (tried by the user). An optional second device of type "Fan" covers it. Turning that on starts fan-only mode if the AC is off, and turning it off is refused while heating or cooling.
  - Fan speed is accepted as levels 1-3 (low, auto, high) or as a percentage.
  - Its limit is one event per second for each kind of setting, so changes are reported one at a time.
  - Its control over the local network is turned off; the web page covers that.

## Files

Each `.hpp` sits next to its `.cpp`. A new source file goes in `SRCS` in `main/CMakeLists.txt`. Headers are included by name only, so keep the names unique.

- `main/main.cpp`: creates everything and runs the main loop
- `main/ac/`: the AC's messages, settings and timer
- `main/ir/`: receiving and sending IR, received codes, saved buttons. `remote.cpp` ties these together.
- `main/network/`: Wi-Fi, web server, Google Home
- `main/system/`: flash storage and the time of day
- `main/www/`: the web page
- `test/`: tests that run on the PC, with stand-ins for ESP-IDF in `test/stubs/`

## Pins

- GPIO 26: IR receiver output (receiver powered from 3V3)
- GPIO 25: IR LED, through an NPN transistor (KSP2222A)

## The AC

- Islandaire in-wall unit, model EZ09E2GSP1S40AA, roughly 15-20 years old. The remote is a ZHF/LW-19, which sellers list as a Chigo remote.
- **Protocol confirmed on 2026-12-30** from a capture of the real remote: the 14-byte Islandaire format documented in https://github.com/crankyoldgit/IRremoteESP8266/issues/2296 (also ESPHome's `islandaire` component). The preamble and checksum match.
- Message layout, from this remote (14 bytes, least significant bit first):

  | Byte | Meaning |
  |---|---|
  | 0-4 | Always `0x22` |
  | 5 | `0x20`, plus `0x04` power on, `0x01` hold, `0x08` off timer active (AC is on), `0x10` on timer active (AC is off) |
  | 6 | Mode: `0x01` heat, `0x03` cool, `0x04` fan only |
  | 7 | Temperature in whole degrees Fahrenheit, 61-88 |
  | 8 | Fan: `0x02` low, `0x06` auto (the remote shows medium, the AC goes to auto), `0x04` high. Plus `0x40` while the timer is active |
  | 9, 11, 12 | `0x00` |
  | 10 | Timer in hours, 1-12, or 0 |
  | 13 | Sum of bytes 0-12, lowest 8 bits |

- Real captures to test against:
  - heat, 69, medium: `222222222224014506000000001A`
  - heat, 69, high: `2222222222240145040000000018`
  - heat, 69, high, hold: `2222222222250145040000000019`
  - heat, 61, high, timer 1 h: `22222222222C013D440001000059`
  - heat, 61, high, timer 12 h: `22222222222C013D44000C000064`
  - off, heat, 61, high, on timer 1 h: `222222222230013D44000100005D`
  - off, heat, 61, high, on timer 12 h: `222222222230013D44000C000068`
- Hold locks the remote's own buttons; the AC's front panel still works.
- The IR library has no Islandaire support and reports these messages as `TEKNOPOINT`. `main/ac/islandaire.cpp` decodes and builds them.
- After changing the IR, timer or button code, run the tests in `test/` on the PC (command at the top of each file). `remote_test.cpp` simulates the hardware and time. Use the compiler in `C:\msys64\ucrt64\bin`; the older MinGW on PATH does not work.

## Hardware

- ESP32-D0WD-V3 (revision v3.0), dual core, 4 MB flash, 40 MHz crystal
- Connected through a CP210x USB-to-serial bridge on COM7
- PSRAM: not checked

## Build

The project uses ESP-IDF v6.1.1. In PowerShell (not cmd):

```powershell
. C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1
idf.py build
idf.py -p COM7 flash monitor
```

- The leading `. ` is required; without it `idf.py` may not be defined in the terminal.
- Set the Wi-Fi name and password with `idf.py menuconfig` > Remote controller. They are saved in `sdkconfig`, as are the Sinric Pro app key, app secret and device IDs. Never put them in `sdkconfig.defaults` or any other committed file, and don't print these values from `sdkconfig`. `set-target` clears them.
- `MINIMAL_BUILD` is on, so list every ESP-IDF component `main` uses in `PRIV_REQUIRES` in `main/CMakeLists.txt`.
- Don't build while the user is building in VS Code; both use `build/`.
- Flashing replaces the program on the board, so only flash when asked to.
- Put settings worth keeping in `sdkconfig.defaults`. `sdkconfig` is generated and ignored by git.
- A full rebuild can take more than 10 minutes. Avoid `fullclean` and `set-target` unless they are needed.
