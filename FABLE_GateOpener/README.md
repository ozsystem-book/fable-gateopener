# FABLE GateOpener

**Apple HomeKit Door Controller via Interphone Pulse**

OZSYSTEM IoT Series #2 — a HomeKit intercom pulse controller built with ESP32-S3 + HomeSpan

---

## Series

```
OZSYSTEM IoT Series
  #1 FABLE KEY        — iPhone BLE proximity automatic door lock   (2026.04)
  #2 FABLE GateOpener — HomeKit intercom pulse controller          ← this project (2026.05~)
```

## Build environment

- **Arduino IDE 2.x** (or PlatformIO)
- **Board**: ESP32S3 Dev Module (N16R8 recommended)
- **Flash**: 16MB
- **PSRAM**: OPI PSRAM
- **USB CDC On Boot**: Enabled
- **Partition Scheme**: Default 4MB with spiffs (16MB)

## Library dependencies

| Library | Version | Purpose |
|-----------|------|------|
| HomeSpan | v2.1.8+ (with PR #950) | Apple HAP implementation |
| EMailSender | v3.0.13+ | Gmail SMTP notifications |
| Adafruit NeoPixel | latest | status RGB LED |

## File structure

```
FABLE_GateOpener.ino    — main sketch (setup/loop)

[Settings + logs]
app_config.h/cpp        — system constants + Settings (NVS persistence)
app_log.h/cpp           — log macros (LOGI/LOGE/LOGW/LOGD/LOGV)
log_ring.h/cpp          — in-memory circular log buffer

[HomeKit]
hap_lock.h/cpp          — LockMechanism 8-state FSM
hap_contact.h           — ContactSensor (exposes door open/closed)

[I/O control]
door_sensor.h/cpp       — magnetic reed sensor input
led_ctrl.h/cpp          — 9 WS2812 RGB LED patterns
boot_button.h/cpp       — multi-function BOOT button
mail_notifier.h/cpp     — Gmail SMTP notifications (separate task)

[Wi-Fi + Web]
wifi_config.h/cpp       — Wi-Fi credential persistence
wifi_portal.h/cpp       — AP-mode captive portal
web_console.h/cpp       — STA-mode 5-tab SPA Web Console

[CLI + system]
serial_cli.h/cpp        — CLI commands (shared by serial + web)
sys_watchdog.h/cpp      — diagnostic watchdog + boot-reason tracking
```

## First-boot user experience

1. Power the board → no credentials detected
2. It brings up the AP `GateOpener-XXXXXX` (open AP, last 6 MAC digits)
3. Select that AP in the iPhone Wi-Fi settings → the captive page appears automatically
4. Pick the home SSID from the nearby Wi-Fi scan results and enter the PW
5. Save → automatic reboot → STA mode + HomeSpan advertising
6. iPhone Home app → Add Accessory → enter the Setup Code `466-37-726`

## Access during operation

| Interface | How to reach it |
|-----------|----------|
| Apple Home app | tap the lock icon on iPhone/iPad/Watch |
| Web Console | `http://<device IP>:8080/` |
| Siri | "Open the front door" |
| Serial CLI | after a USB-C connection, 115200 8N1, `help` |

## Pin assignment

| GPIO | Function |
|------|------|
| GPIO13 | RELAY_OUT (active-HIGH, intercom pulse) |
| GPIO12 | DOOR_SENSE (INPUT_PULLUP, magnetic reed) |
| GPIO48 | STATUS_LED (WS2812) |
| GPIO0  | BOOT button (manual trigger + reset) |

## Book

The book that explains this firmware: **"FABLE GateOpener — Upgrade Your Intercom with ESP32"**

## License

CC BY-NC 4.0 (firmware + book text)

## Author

Woo Hyuk Joon (OZSYSTEM) · embedded developer with 30 years of experience
