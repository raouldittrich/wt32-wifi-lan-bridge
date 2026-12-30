# WiFi-LAN Bridge for WT32-ETH01

Connects **one** Ethernet device to your WiFi, transparently. The device keeps its own MAC address and gets its own IP address from your router. No NAT, no second subnet.

I built it for a Logitech Squeezebox Radio using its factory 18V power supply that kept losing its connection to the music server in standby. I have a second one for my Logitech Squeezebox Boom with 12V power supply that also struggles to hold the WiFi connection. 

It also suits other low-bandwidth devices with a LAN port and a power supply between 7-35V that can also power the WT32-ETH01, e.g. IP phones, scanners etc. 

![Enclosure](docs/enclosure.png)

## Features

- Transparent layer 2 forwarding, so DHCP, broadcasts and server discovery work as usual
- Learns the attached device automatically and adapts when you plug in another one
- Setup over a serial terminal, no credentials in the source code
- WiFi power saving is off
- Recovers by itself:
  - reconnects every 5 s after losing WiFi, reboots after 10 min offline
  - reconnects if the device keeps sending for 2 min without getting any reply
  - renews the LAN link after outages of more than 30 s, so the device refreshes its IP address
  - watchdog reboots the ESP32 if the firmware hangs

## Limitations

- Exactly one device on the LAN port, **no switch**
- 2.4 GHz WiFi only
- Fine for audio streaming, not meant for high-bandwidth video or NAS use (throughput not measured)
- The bridge has no IP address, so there is no web interface and no over-the-air update
- The WiFi password is stored unencrypted in the ESP32 flash

## Status

| Part                                                        | State                                                  |
| ----------------------------------------------------------- | ------------------------------------------------------ |
| Flashing, setup, device detection, WiFi (WPA2) and LAN link | Confirmed on hardware with 1.1.0                       |
| Reconnect, stall detection, reboot after long outage        | Tested in an emulator with simulated events            |
| 1.1.1                                                       | Only the `status` text changed, tested in the emulator |
| Long-term standby test                                      | Not completed yet                                      |
| Enclosure                                                   | Checked in CAD and printed on Bambu in PLA             |

## Hardware

- WT32-ETH01 (ESP32 with LAN8720 Ethernet)
- USB-to-TTL adapter with **3.3 V** logic level, for example FT232RL (for flashing and setup) and exposed 5V power to power the WT32 during flashing and remote console

To share the power supply of the attached device, as I do with the 18 V supply of the radio:

- LM2596 step-down module with electrolyte capacitor on the 5V side 
- 2 × DC panel jack 5.5 × 2.1 mm and a DC cable, plug to plug
- 3D-printed [enclosure](enclosure/README.md)

## Wiring

    18 V supply -> jack IN (+) ---+---------------------> jack OUT (+) -> device
                                  |
                                  ------------------> LM2596 IN+
                                                      LM2596 OUT+ (5.0 V) --> 5V  WT32-ETH01
    jack IN (-) --- jack OUT (-) --- LM2596 IN- / OUT- ---------------------> GND WT32-ETH01

- **Set the LM2596 to 5.0 V before connecting the ESP32.** A higher voltage destroys the board.
- **Check voltage and polarity for your device.** The radio uses 18 V with the positive pole on the inside. The DC output passes the input voltage straight through.
- Place the capacitor directly at 5V and GND of the WT32-ETH01.
- Power the board through the 5V pin only, never 5V and 3V3 at the same time.

## Flashing

Download the firmware from the [Releases page](https://github.com/raouldittrich/wt32-wifi-lan-bridge/releases).

| USB-TTL adapter | WT32-ETH01                         |
| --------------- | ---------------------------------- |
| TXD             | RX0 (programming pins next to IO0) |
| RXD             | TX0                                |
| GND             | GND                                |
| –               | connect IO0 to GND                 |

The pins labelled RXD/TXD next to 485_EN belong to a different port. Leave VCC of the adapter unconnected.

To find out the USB to COM port mapping use 

```
python -m serial.tools.list_ports -v
```


Connect IO0 to GND, then switch on the 5 V supply.

1. Flash (adjust the port) using Python, you can also use other flashing tools for ESP32 or ESPHome Web

2.     pip install "esptool<5" pyserial
       python -m esptool --chip esp32 --port COM5 --baud 460800 --before no_reset --after no_reset write_flash 0x0 wifi_lan_bridge_v1.1.1_full.bin

3. **Switch off the power, remove the IO0–GND connection, then switch it back on.** During operation IO0 carries the Ethernet clock and must not be shorted to GND.

Alternatively, flash the `full` file in Chrome or Edge with [ESPHome Web](https://web.esphome.io) (Connect, then Install).

**Updating:** write the `update` file to `0x10000` instead. This keeps the WiFi settings, whereas the `full` file erases them.

    python -m esptool --chip esp32 --port COM5 --baud 460800 --before no_reset --after no_reset write_flash 0x10000 wifi_lan_bridge_v1.1.1_update.bin

## Setup

Open a serial terminal with 115200 baud, for example:

    python -m serial.tools.miniterm COM5 115200

Enter your WiFi data. Type spaces and special characters as they are, without quotes:

    ssid MyNetwork
    pass MyPassword
    reboot

Then connect the device to the LAN port. The bridge learns its MAC address, reboots once and joins the WiFi network. A successful start looks like this:

    I (3468) bridge: WiFi: connected, channel 6
    I (5363) bridge: LAN: link up

| Command           | Effect                                                       |
| ----------------- | ------------------------------------------------------------ |
| `ssid <name>`     | store WiFi name                                              |
| `pass <password>` | store WiFi password                                          |
| `status`          | show device, signal strength, link state and packet counters |
| `forget-device`   | forget the learned device and reboot                         |
| `factory-reset`   | erase all settings and reboot                                |
| `reboot`          | apply settings                                               |

The bridge stays offline until it has received data from a device on the LAN port. Until then `status` shows `off, waiting for a device on the LAN port`. A link alone is not enough: devices with their own WiFi, such as the Squeezebox Radio, must be switched to Ethernet in their network settings. If your router filters MAC addresses, allow the address of the attached device.

## Troubleshooting

| Problem                                                        | Check                                                                     |
| -------------------------------------------------------------- | ------------------------------------------------------------------------- |
| esptool: `Failed to connect`                                   | IO0 was not connected to GND at power-on, port in use, or TXD/RXD swapped |
| No output in the terminal                                      | IO0 still connected to GND? TXD/RXD swapped?                              |
| `SSID not found`                                               | 2.4 GHz enabled? Spelling?                                                |
| `check password`                                               | Enter the password again                                                  |
| `waiting for a device on the LAN port` although the link is up | The device is still using its own WiFi, switch it to Ethernet             |
| `LAN: link down`                                               | Cable, and is Ethernet enabled on the device?                             |
| Reboots while transmitting                                     | Missing capacitor or weak 5 V supply                                      |
| `failed to load RF calibration data`                           | Harmless, appears on the first start after flashing                       |
| Weak signal in `status`                                        | Down to about -70 dBm is good, below -75 dBm move the bridge              |

## Building

Install [ESP-IDF](https://github.com/espressif/esp-idf) 5.5, then:

    cd firmware
    idf.py set-target esp32 build

`WIFI_COUNTRY` in `firmware/main/main.c` is set to `DE`. Outside Europe, change it to your country code and rebuild.

The firmware uses the internal ESP-IDF header `esp_private/wifi.h` for raw frame access. Other ESP-IDF versions may need changes.

## Changelog

- **1.1.1** – `status` now shows why WiFi is off (not configured, or waiting for a device).
- **1.1.0** – English interface and documentation. Commands renamed: `mac-reset` → `forget-device`, `loeschen` → `factory-reset`, `neustart` → `reboot`. Existing settings are kept when updating.
- **1.0.1** – Fixed a reboot loop caused by a timer underflow right after boot.
- **1.0.0** – First version, do not use.

## License

[MIT](LICENSE). The prebuilt firmware includes ESP-IDF and other third-party components under their own licenses, listed in `THIRD_PARTY_LICENSES.txt` in each release.

Code, enclosure and documentation were created with the help of AI (Claude).

This project is not affiliated with Logitech, Espressif or Wireless-Tag. Squeezebox is a trademark of its owner and is only used to describe compatibility. You build and use this at your own risk.
