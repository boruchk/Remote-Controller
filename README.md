# ESP32 IR Remote

An ESP32 that acts as the infrared remote for an air conditioner, controlled from a web page or Google Home. It can also learn buttons from other IR remotes.

Written in C++ with ESP-IDF.

## Features

- **AC control:** power, mode (cool, heat, fan only), temperature (61-88 F) and fan speed (low, auto, high).
- **Timer:** turns the AC on or off after 15 minutes to 12 hours. It continues after a power cut.
- **Saved buttons:** point a remote at the receiver, then name and save the code. Up to 24 buttons.
- **Received codes:** shows the last 8 codes, on the web page and the serial monitor.
- **Google Home:** voice and app control through [Sinric Pro](https://sinric.pro). Optional.

Changes made with the AC's own remote are picked up when the receiver sees them.

### Limitations

- AC control only works with Islandaire units that use the 14-byte protocol of the ZHF/LW-19 remote. Tested on model EZ09E2GSP1S40AA.
- The AC does not report its state, so the page shows the last settings sent or received.
- There is no room temperature sensor. Google Home shows the room as 32 F.
- The web page has no password. Use it on a trusted home network only.

## Hardware

- ESP32 development board with 4 MB flash and chip revision 3.0 or later
- IR receiver module (VS1838B)
- 940 nm IR LED
- NPN transistor (KSP2222A or similar)
- 47 ohm and 470 ohm resistors

| Part | Connection |
|---|---|
| Receiver OUT | GPIO 26 |
| Receiver VCC | 3V3 |
| Receiver GND | GND |
| LED anode (long leg) | 5V, through the 47 ohm resistor |
| LED cathode | Transistor collector |
| Transistor base | GPIO 25, through the 470 ohm resistor |
| Transistor emitter | GND |

Check the pin order in the datasheets of your receiver and transistor, as it varies. Point the LED at the AC.

## Setup

1. Install [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/) v6.1 or later. The project is developed with v6.1.1.
2. Clone this repository and open an ESP-IDF terminal in its folder.
3. Run `idf.py menuconfig`, open **Remote controller**, and enter your Wi-Fi name and password. The network must be 2.4 GHz.
4. Connect the board by USB, then build and flash it:

   ```
   idf.py build
   idf.py flash monitor
   ```

   The first build downloads the required components and can take more than 10 minutes.

   The port is found automatically. If the wrong one is picked, add it yourself: `idf.py -p PORT flash monitor`. To find it, see which port appears when you plug the board in:

   | System | Where to look | Example |
   |---|---|---|
   | Windows | Device Manager > Ports (COM & LPT) | `COM3` |
   | macOS | `ls /dev/cu.*` | `/dev/cu.usbserial-0001` |
   | Linux | `ls /dev/ttyUSB* /dev/ttyACM*` | `/dev/ttyUSB0` |

   If no port appears, try another USB cable (some only carry power) or install the driver for the board's USB chip, usually CP210x or CH340.
5. Open `http://remote.local`. If that does not load, use the IP address shown in the serial monitor.

The Wi-Fi and Sinric Pro details are stored in `sdkconfig`, which git ignores. They are also in the built firmware, so do not share either one.

### Google Home (optional)

1. Create a Sinric Pro account and add a **Thermostat** device (heat, cool, off) or a **Window AC** device (cool, fan only, off).
2. To control the fan speed as well, add a second device of type **Fan**.
3. In `idf.py menuconfig` > **Remote controller**, enter the app key, the app secret and the device IDs. Build and flash again.
4. In the Google Home app, add Sinric Pro as a linked service.

The Device section of the web page shows whether Google Home is connected.

## Project structure

| Folder | Contents |
|---|---|
| `main/ac` | AC protocol, settings and timer |
| `main/ir` | Receiving and sending IR, saved buttons |
| `main/network` | Wi-Fi, web server, Google Home |
| `main/system` | Flash storage and clock |
| `main/www` | Web page |
| `test` | Tests that run on a PC |

The command to build each test is at the top of its file. A C++23 compiler is required.
