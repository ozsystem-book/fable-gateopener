// =============================================================================
// app_config.h
//   Global settings of the FABLE GateOpener firmware
//   - pin map, timing defaults, NVS key namespaces
//   - values changeable at run time are persisted to NVS by the Settings class (app_config.cpp)
//   - values fixed at build time are #defines
//
//   Book mapping:
//     - Ch 2: development environment and materials (constants such as FW_VERSION)
//     - Ch 10: Settings + NVS Preferences
// =============================================================================
#pragma once

#include <Arduino.h>

// =====================================================================
// Firmware metadata
// =====================================================================
#define FW_NAME        "GateOpener"
#define FW_VERSION     "1.2.6"   // direct SNTP init (esp_sntp_*) + setenv/tzset applied first, display independent of TZ
#define FW_BUILD_DATE  __DATE__ " " __TIME__

// =====================================================================
// HomeKit accessory information
// =====================================================================
#define HK_DISPLAY_NAME    "Hyeongwan-Door"   // mDNS host (ASCII only)
#define HK_MANUFACTURER    "OZ-Systems"
#define HK_MODEL           "ESP32S3-Lock-v1"
#define HK_CATEGORY        Category::Locks    // category shown in the Home app

// HomeKit Setup Code (8 digits, no hyphens)
// HomeSpan shows it internally in 4-3 or 3-2-3 form
//
// !!! Rejected code patterns !!!
//   Per the HomeKit spec, HomeSpan rejects codes that are too simple and halts the sketch:
//     - the same digit repeated: 11111111, 22222222, ...
//     - ascending/descending: 12345678, 87654321
//     - other simple patterns
//   → "Invalid request to change Setup Code to 'XXXX'. Code too simple." message
//
// !!! Review when hardening security in 9.2 Phase 2.x (when exposed externally) !!!
//   46637726 is HomeSpan's public default, so it is unsuitable for a real installation.
//   After pairing the NVS value takes priority, so change it to a random 8 digits with the 'S <code>' CLI command.
#define HK_DEFAULT_SETUP_CODE  "46637726"

// =====================================================================
// GPIO pin map (ESP32-S3)
// =====================================================================
#define PIN_RELAY        13   // relay output - active-HIGH (shorts the intercom)
#define PIN_DOOR_SENSOR  12   // magnetic reed sensor input (INPUT_PULLUP)
#define PIN_STATUS_LED   48   // on-board RGB LED (WS2812)
#define PIN_BOOT_BTN     0    // BOOT button - multi-function

// =====================================================================
// Operating timing defaults (can be overridden from NVS)
// =====================================================================
#define DEFAULT_PULSE_MS              500    // intercom button short time (ms)
// Time-zone offset (seconds from UTC). KST = UTC+9 = 9*3600 = 32400.
//   Stored in seconds so half-hour regions such as +5:30 (India, 19800) can be expressed.
//   Valid range: -12h(-43200) ~ +14h(50400).
#define DEFAULT_GMT_OFFSET_SEC        32400
#define DEFAULT_AUTO_RELOCK_MS        5000   // automatic Unsecured → Secured return (ms, when the sensor is unused)
#define DEFAULT_SENSOR_OPEN_TIMEOUT   10000  // maximum wait for the door to open after the pulse (ms)
#define DEFAULT_SENSOR_STUCK_TIMEOUT  20000  // maximum time the door may stay open (ms)

// Safe timing ranges (checked by set commands from CLI/Web)
#define MIN_PULSE_MS         100
#define MAX_PULSE_MS         2000
#define MIN_RELOCK_MS        1000
#define MAX_RELOCK_MS        30000
#define MIN_SENSOR_TIMEOUT   3000     // door sensor timeout minimum
#define MAX_SENSOR_TIMEOUT   60000    // door sensor timeout maximum

// Button input timing
#define BTN_DEBOUNCE_MS      50
#define BTN_LONG_PRESS_MS    5000     // 5 s long press = reset Wi-Fi credentials
#define BTN_FACTORY_PRESS_MS 10000    // 10 s long press = factory reset

// Door sensor debounce (absorbs magnet chatter + ADC noise)
#define SENSOR_DEBOUNCE_MS   100      // a new state is accepted after holding for 100 ms
#define SENSOR_VERIFY_MS     1000     // CLOSING_VERIFY stage - wait for the closed state to settle

// =====================================================================
// Relay polarity
// =====================================================================
// Active-HIGH: the usual SSR polarity. ON=HIGH, OFF=LOW
// LOW (door shut) guaranteed at boot - Fail-Safe Open
#define RELAY_ON   HIGH
#define RELAY_OFF  LOW

// =====================================================================
// Door sensor polarity
// =====================================================================
// INPUT_PULLUP + magnetic reed switch + GND connection
//   closed (magnet near) = reed closed = shorted to GND = LOW
//   open   (magnet away) = reed open   = pull-up = HIGH
#define DOOR_CLOSED  LOW
#define DOOR_OPEN    HIGH

// =====================================================================
// Log system
// =====================================================================
enum LogLevel : uint8_t {
  LOG_NONE  = 0,
  LOG_ERR   = 1,
  LOG_INFO  = 2,
  LOG_DEBUG = 3,
  LOG_VRB   = 4,
  LOG_ALL   = 5
};

#define DEFAULT_LOG_LEVEL  LOG_INFO
#define RING_LOG_SIZE      256       // number of lines in the circular log buffer (Web Console Log tab)

// =====================================================================
// Trigger source enum (interface reserved in advance in design document 9.4)
// =====================================================================
// The source is stated when LockMechanism::trigger() is called → recorded in the log
// PROXIMITY/AUTOMATION are unused in v1.0 but the enum is defined in advance
enum TriggerSource : uint8_t {
  SRC_HOMEKIT    = 0,   // Home app/Siri/HAP command
  SRC_WEB        = 1,   // Web Console "manual door open" button
  SRC_CLI        = 2,   // serial/web CLI unlock command
  SRC_BUTTON     = 3,   // short press of the physical BOOT button
  SRC_PROXIMITY  = 4,   // (reserved) ESP-NOW proximity detection - Phase 3 parking lot
  SRC_AUTOMATION = 5    // (reserved) Home app automation
};

const char* triggerSourceName(TriggerSource s);

// =====================================================================
// NVS namespaces - designed to minimise wear
// =====================================================================
//
// [Design principle — write to flash only what truly needs to persist]
//   ESP32 NVS is managed not per key but per "page (4KB)", and all keys of the
//   same namespace share the same page pool. If frequently written keys wear out a
//   page, "rarely changed important data" (Wi-Fi PW etc.) sitting on the same page
//   can be damaged along with it.
//
//   In the earlier single "door" namespace layout, high-frequency writes such as
//   boot count/reboot history and mail_last_ip shared a page pool with the Wi-Fi
//   credentials, and in long-term operation the credentials were seen to be lost entirely.
//
// [Fix — remove high-frequency writes from flash altogether]
//   1) boot diagnostics (count, reason)      → moved to RTC_NOINIT memory
//                                              (sys_watchdog.cpp, NVS write 0)
//   2) mail_last_ip                          → RAM only (no persistence needed)
//   3) only user-saved settings/creds        → kept in NVS_NS_CFG alone
//                                              + change-detecting write (skip same value)
//
//   → NVS writes at boot during normal operation approach zero. CFG is written only
//     when the user actually changes a setting, so CFG page wear drops dramatically.
//
// [Per-phase prefix convention — avoiding collisions]
//   "door_*"    v1.0 main firmware
//   "ota"       (reserved) Phase 2 OTA
//   "proximity" (reserved) Phase 3 parking lot
#define NVS_NS_CFG   "door_cfg"    // settings/credentials (user-saved values only)

// NVS keys (each under 16 chars recommended)
#define NVS_KEY_PULSE_MS       "pulse_ms"
#define NVS_KEY_RELOCK_MS      "relock_ms"
#define NVS_KEY_GMT_OFFSET     "gmt_off_sec"   // time-zone offset (seconds, int32)
#define NVS_KEY_LOG_LEVEL      "log_level"
#define NVS_KEY_HS_LOG_LEVEL   "hs_log_level"
#define NVS_KEY_HS_LOG_LEVEL   "hs_log_level"
#define NVS_KEY_WEB_USER       "web_user"
#define NVS_KEY_WEB_PASS       "web_pass"
#define NVS_KEY_WIFI_SSID      "wifi_ssid"
#define NVS_KEY_WIFI_PASS      "wifi_pass"
#define NVS_KEY_AP_FALLBACK    "ap_fallback"
#define NVS_KEY_LED_BRIGHT     "led_bright"
#define NVS_KEY_SENSOR_ENABLED "snsr_en"
#define NVS_KEY_SENSOR_OPEN_TO "snsr_open_to"
#define NVS_KEY_SENSOR_STUCK_TO "snsr_stuck_to"
// Notifier (Gmail SMTP)
#define NVS_KEY_MAIL_ENABLED   "mail_en"
#define NVS_KEY_MAIL_FROM      "mail_from"
#define NVS_KEY_MAIL_PASS      "mail_pass"
#define NVS_KEY_MAIL_TO        "mail_to"
// mail_last_ip became RAM only, so it has no NVS key (for IP change detection within the boot session)
#define NVS_KEY_MAIL_EVT_MASK  "mail_evt_msk"   // per-event ON/OFF bitmask

// LED default brightness
#define DEFAULT_LED_BRIGHTNESS  80

// =====================================================================
// Captive Portal AP mode
// =====================================================================
#define AP_SSID_PREFIX       "GateOpener-"   // 6 MAC digits appended automatically
#define AP_PASSWORD          ""              // empty string = open AP (setup convenience first)
#define AP_IP_ADDR           "192.168.4.1"
#define AP_TIMEOUT_MS        (10UL * 60UL * 1000UL)  // reboot after 10 min of inactivity

// =====================================================================
// Settings class - manages NVS-persisted settings
// =====================================================================
class Settings {
public:
  void begin();                          // load NVS (defaults if absent)
  void resetToDefaults();                // every value to its default (also stored to NVS)

  // Getters
  uint16_t  pulseMs()    const { return _pulseMs; }
  uint16_t  relockMs()   const { return _relockMs; }
  int32_t   gmtOffsetSec() const { return _gmtOffsetSec; }
  LogLevel  logLevel()   const { return _logLevel; }
  uint8_t   hsLogLevel() const { return _hsLogLevel; }
  uint8_t   ledBrightness() const { return _ledBright; }
  bool      sensorEnabled()  const { return _sensorEnabled; }
  uint16_t  sensorOpenTimeoutMs()  const { return _sensorOpenTo; }
  uint16_t  sensorStuckTimeoutMs() const { return _sensorStuckTo; }
  bool      mailEnabled()       const { return _mailEnabled; }
  const String& mailFrom()      const { return _mailFrom; }
  const String& mailPass()      const { return _mailPass; }
  const String& mailTo()        const { return _mailTo; }
  uint8_t   mailEventMask()     const { return _mailEvtMask; }
  const String& mailLastIp()    const { return _mailLastIp; }
  const String& webUser() const { return _webUser; }
  const String& webPass() const { return _webPass; }

  // Setters - store to NVS at once after validating the value. true on success
  bool setPulseMs(uint16_t v);
  bool setRelockMs(uint16_t v);
  bool setGmtOffsetSec(int32_t v);
  bool setLogLevel(uint8_t v);
  bool setHsLogLevel(uint8_t v);
  bool setLedBrightness(uint8_t v);
  bool setSensorEnabled(bool v);
  bool setSensorOpenTimeoutMs(uint16_t v);
  bool setSensorStuckTimeoutMs(uint16_t v);
  bool setMailEnabled(bool v);
  bool setMailFrom(const String& v);
  bool setMailPass(const String& v);
  bool setMailTo(const String& v);
  bool setMailEventMask(uint8_t v);
  bool setMailLastIp(const String& v);
  bool setWebUser(const String& v);
  bool setWebPass(const String& v);

private:
  uint16_t _pulseMs       = DEFAULT_PULSE_MS;
  uint16_t _relockMs      = DEFAULT_AUTO_RELOCK_MS;
  int32_t  _gmtOffsetSec  = DEFAULT_GMT_OFFSET_SEC;
  LogLevel _logLevel      = DEFAULT_LOG_LEVEL;
  uint8_t  _hsLogLevel    = 0;                                // HomeSpan's own log - 0=operational default
  uint8_t  _ledBright     = DEFAULT_LED_BRIGHTNESS;
  bool     _sensorEnabled = false;
  uint16_t _sensorOpenTo  = DEFAULT_SENSOR_OPEN_TIMEOUT;
  uint16_t _sensorStuckTo = DEFAULT_SENSOR_STUCK_TIMEOUT;
  bool     _mailEnabled   = false;
  String   _mailFrom      = "";
  String   _mailPass      = "";
  String   _mailTo        = "";
  uint8_t  _mailEvtMask   = 0xFF;     // all events ON by default (receive everything once the user enables mail)
  String   _mailLastIp    = "";
  String   _webUser       = "admin";
  String   _webPass       = "change-me";
};

// Global Settings instance
extern Settings settings;
