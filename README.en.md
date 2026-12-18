# FABLE GateOpener

[한국어](README.md) · English

**OZSYSTEM IoT Guide Series, Book 2 — Bring an Existing Intercom into Apple Home**

FABLE GateOpener uses an ESP32-S3 and HomeSpan to control the door-release button on an existing intercom. When you unlock the entry in Apple Home, the firmware sends a short relay pulse to the intercom. An optional door sensor reports whether the door is physically open or closed.

## Companion guide and source code

The companion guide, *Upgrade Your Intercom with ESP32* (DIY Smart Home with ESP32, Book 2), is published as an e-book on December 24, 2026. [Pre-order it on Apple Books](https://books.apple.com/us/book/id6848897924); Amazon Kindle and Google Play Books editions are coming soon.

| Guide topic | Where to look in the firmware |
| --- | --- |
| HomeKit lock states and relay pulse | [hap_lock.cpp](FABLE_GateOpener/hap_lock.cpp) |
| First-time Wi-Fi setup and captive portal | [wifi_portal.cpp](FABLE_GateOpener/wifi_portal.cpp) |
| Web console and event logs | [web_console.cpp](FABLE_GateOpener/web_console.cpp), [log_ring.cpp](FABLE_GateOpener/log_ring.cpp) |

## Getting started

1. Open [FABLE_GateOpener.ino](FABLE_GateOpener/FABLE_GateOpener.ino) in Arduino IDE 2.x.
2. Select the **ESP32S3 Dev Module** profile and install HomeSpan, EMailSender and Adafruit NeoPixel. Match flash and PSRAM settings to your hardware.
3. Read the [firmware README (Korean)](FABLE_GateOpener/README.md) for the board settings, pin map and first-boot setup.

## License

The firmware is licensed under [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/).
