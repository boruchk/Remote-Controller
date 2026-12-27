# CLAUDE.md

Guidance for Claude Code when working in this project. The rules in `../Claude_Rules.md` also apply (plan before writing code, work in a git branch).

## Use case

An ESP32-based universal remote control. Goals, in order:

1. **Read IR codes:** receive the signals from an ordinary IR remote and display the decoded codes, initially through the serial monitor.
2. **Send IR codes:** transmit those codes so the device can act as the remote.
3. **Control it remotely:** over Wi-Fi from a web page first, then through Google Home.

It must be able to control an air conditioner, not just TV-type remotes. AC remotes generally send their full state (power, mode, temperature, fan) in every message, so the device has to build messages, not only replay recordings.

## Status and plan

1. **Read codes:** written, not tested with real IR hardware.
2. **Wi-Fi and web page:** written on the `wifi-web-page` branch, not tested on the board. Shows device status and received codes.
3. **Send codes:** `IrSender` with `CONFIG_IRREMOTE_TX_HW_CARRIER=y`. Ignore the receiver while sending. Test by replaying a recording first.
4. **AC controls and saved buttons:** `AcController` holds the AC state and is the only path to the AC, for the web page, Google Home and the AC's own remote (heard by the receiver). An `IslandaireProtocol` class builds the messages. State and saved buttons go in NVS. Combine quick changes into one command.
5. **Google Home:** Sinric Pro's window AC device. It has no fan-only mode and uses Celsius, while the AC uses whole degrees Fahrenheit.

Check firmware size after every build and free memory (on the web page) after every step; RAM is the tighter limit.

## Decisions

Agreed on 2026-12-26:

- **Language:** C++ on ESP-IDF v6.1.1. No Python on the device.
- **IR library:** `jorgecis/irremoteidf` (an ESP-IDF port of IRremoteESP8266) for reading and sending. Its authors have not verified it on real IR hardware, so test it on the bench before building on it. If it fails, compare against IRremoteESP8266 on Arduino.
- **Wi-Fi control:** a web page served by `esp_http_server`, built before Google Home. No password, home network only.
- **Google Home:** Sinric Pro through its ESP-IDF component. Matter (as a thermostat) is a possible later upgrade; the user has a Nest Mini, which works as a Matter hub.

Still open:

- Which protocol the user's AC uses

## Pins

- GPIO 26: IR receiver output (receiver powered from 3V3)
- GPIO 25: reserved for the IR LED, through an NPN transistor (KSP2222A)

## The AC

- Islandaire in-wall unit, model EZ09E2GSP1S40AA, roughly 15-20 years old. The remote is a ZHF/LW-19, which sellers list as a Chigo remote.
- The IR library has no Islandaire support. A 14-byte protocol for a different Islandaire unit (EZ12A1GSP1S10AL) is documented in https://github.com/crankyoldgit/IRremoteESP8266/issues/2296 and implemented in ESPHome's `islandaire` component. Not confirmed to match this AC.
- If it does match, the library reports it as `TEKNOPOINT` or fails to decode it, and the printed AC settings are wrong. Codes would start with `22 22 22 22 22`.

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
- Set the Wi-Fi name and password with `idf.py menuconfig` > Remote controller. They are saved in `sdkconfig`. Never put them in `sdkconfig.defaults` or any other committed file, and don't print `sdkconfig`'s password. `set-target` clears them.
- `MINIMAL_BUILD` is on, so list every ESP-IDF component `main` uses in `PRIV_REQUIRES` in `main/CMakeLists.txt`.
- Don't build while the user is building in VS Code; both use `build/`.
- Flashing replaces the program on the board, so only flash when asked to.
- Put settings worth keeping in `sdkconfig.defaults`. `sdkconfig` is generated and ignored by git.
- A full rebuild can take more than 10 minutes. Avoid `fullclean` and `set-target` unless they are needed.
