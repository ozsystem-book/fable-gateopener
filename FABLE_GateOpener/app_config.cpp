// =============================================================================
// app_config.cpp
//   NVS persistence implementation of the Settings class
//   - uses Preferences (NVS), flushed immediately on every set() call
//   - returns false on a failed value check, with NVS unchanged
// =============================================================================
#include "app_config.h"
#include <Preferences.h>

// Global instance
Settings settings;

// Trigger source → string (used in the log format)
const char* triggerSourceName(TriggerSource s) {
  switch (s) {
    case SRC_HOMEKIT:    return "HOMEKIT";
    case SRC_WEB:        return "WEB";
    case SRC_CLI:        return "CLI";
    case SRC_BUTTON:     return "BUTTON";
    case SRC_PROXIMITY:  return "PROXIMITY";
    case SRC_AUTOMATION: return "AUTOMATION";
    default:             return "UNKNOWN";
  }
}

// =====================================================================
// Settings implementation
// =====================================================================
// Load values from NVS. If a key is absent, keep the default and do not store it in NVS
// (it is first written to NVS at the first set() → minimal wear)
void Settings::begin() {
  // --- settings/credentials: NVS_NS_CFG (low frequency, protected) ---
  Preferences p;
  if (p.begin(NVS_NS_CFG, true)) {   // try read-only first
    _pulseMs  = p.getUShort(NVS_KEY_PULSE_MS,  DEFAULT_PULSE_MS);
    _relockMs = p.getUShort(NVS_KEY_RELOCK_MS, DEFAULT_AUTO_RELOCK_MS);
    _gmtOffsetSec = p.getInt(NVS_KEY_GMT_OFFSET, DEFAULT_GMT_OFFSET_SEC);
    _logLevel = (LogLevel)p.getUChar(NVS_KEY_LOG_LEVEL, DEFAULT_LOG_LEVEL);
    _hsLogLevel = p.getUChar(NVS_KEY_HS_LOG_LEVEL, 0);   // 0=operational default
    _ledBright = p.getUChar(NVS_KEY_LED_BRIGHT, DEFAULT_LED_BRIGHTNESS);
    _sensorEnabled = p.getBool(NVS_KEY_SENSOR_ENABLED, false);
    _sensorOpenTo  = p.getUShort(NVS_KEY_SENSOR_OPEN_TO,  DEFAULT_SENSOR_OPEN_TIMEOUT);
    _sensorStuckTo = p.getUShort(NVS_KEY_SENSOR_STUCK_TO, DEFAULT_SENSOR_STUCK_TIMEOUT);
    _mailEnabled = p.getBool(NVS_KEY_MAIL_ENABLED, false);
    _mailFrom    = p.getString(NVS_KEY_MAIL_FROM, "");
    _mailPass    = p.getString(NVS_KEY_MAIL_PASS, "");
    _mailTo      = p.getString(NVS_KEY_MAIL_TO, "");
    _mailEvtMask = p.getUChar(NVS_KEY_MAIL_EVT_MASK, 0xFF);
    _webUser  = p.getString(NVS_KEY_WEB_USER, "admin");
    _webPass  = p.getString(NVS_KEY_WEB_PASS, "change-me");
    p.end();
  }
  // (on a first boot where the CFG namespace does not exist yet, the defaults above stay)

  // mail_last_ip is not stored in NVS (RAM only).
  //   IP change detection compares with the previously notified IP "within this boot
  //   session", and after a reboot a boot notice mail goes out anyway. Persistent storage is
  //   unnecessary, and writing it on every boot was a cause of flash wear, so it was removed.
  _mailLastIp = "";
}

// Reset every value to its default and clear NVS too
void Settings::resetToDefaults() {
  // Reset CFG (settings/credentials). mail_last_ip is RAM only, so not an NVS target.
  // The DIAG/RT namespaces no longer exist (diagnostics moved to RTC memory).
  Preferences p;
  if (p.begin(NVS_NS_CFG, false)) {
    p.clear();
    p.end();
  }
  _pulseMs  = DEFAULT_PULSE_MS;
  _relockMs = DEFAULT_AUTO_RELOCK_MS;
  _gmtOffsetSec = DEFAULT_GMT_OFFSET_SEC;
  _logLevel = DEFAULT_LOG_LEVEL;
  _hsLogLevel = 0;
  _ledBright = DEFAULT_LED_BRIGHTNESS;
  _sensorEnabled = false;
  _sensorOpenTo  = DEFAULT_SENSOR_OPEN_TIMEOUT;
  _sensorStuckTo = DEFAULT_SENSOR_STUCK_TIMEOUT;
  _mailEnabled = false;
  _mailFrom    = "";
  _mailPass    = "";
  _mailTo      = "";
  _mailEvtMask = 0xFF;
  _mailLastIp  = "";
  _webUser  = "admin";
  _webPass  = "change-me";
}

// =====================================================================
// Single-key NVS write helpers — all in the NVS_NS_CFG namespace
// -----------------------------------------------------------------------------
// [Change-detecting write (read-before-write)]
//   Arduino Preferences::putXxx() writes to flash again even when the value is
//   unchanged (it does not compare with the existing value internally). Most settings
//   rarely change once set, so overwriting the same value each time is pure wear.
//   Each helper first reads the current value and skips the write if it is the same.
//     - fewer flash erase/rotation cycles → longer NVS life
//     - the return value means "the value is logically in effect", so true even when skipped
// =====================================================================
static bool nvsWriteUShort(const char* key, uint16_t v) {
  Preferences p;
  if (!p.begin(NVS_NS_CFG, false)) return false;
  bool ok = true;
  if (!p.isKey(key) || p.getUShort(key, (uint16_t)(v ^ 0xFFFF)) != v) {  // write only when changed
    ok = (p.putUShort(key, v) > 0);
  }
  p.end();
  return ok;
}
static bool nvsWriteUChar(const char* key, uint8_t v) {
  Preferences p;
  if (!p.begin(NVS_NS_CFG, false)) return false;
  bool ok = true;
  if (!p.isKey(key) || p.getUChar(key, (uint8_t)~v) != v) {
    ok = (p.putUChar(key, v) > 0);
  }
  p.end();
  return ok;
}
static bool nvsWriteInt(const char* key, int32_t v) {
  Preferences p;
  if (!p.begin(NVS_NS_CFG, false)) return false;
  bool ok = true;
  if (!p.isKey(key) || p.getInt(key, ~v) != v) {   // write only when changed
    ok = (p.putInt(key, v) > 0);
  }
  p.end();
  return ok;
}
static bool nvsWriteString(const char* key, const String& v) {
  Preferences p;
  if (!p.begin(NVS_NS_CFG, false)) return false;
  bool ok = true;
  if (!p.isKey(key) || p.getString(key, String()) != v) {
    ok = (p.putString(key, v) > 0);
  }
  p.end();
  return ok;
}
static bool nvsWriteBool(const char* key, bool v) {
  Preferences p;
  if (!p.begin(NVS_NS_CFG, false)) return false;
  bool ok = true;
  if (!p.isKey(key) || p.getBool(key, !v) != v) {
    ok = p.putBool(key, v);
  }
  p.end();
  return ok;
}

// mail_last_ip became RAM only, so it needs no NVS write helper (removed).

bool Settings::setPulseMs(uint16_t v) {
  if (v < MIN_PULSE_MS || v > MAX_PULSE_MS) return false;
  _pulseMs = v;
  return nvsWriteUShort(NVS_KEY_PULSE_MS, v);
}

bool Settings::setRelockMs(uint16_t v) {
  if (v < MIN_RELOCK_MS || v > MAX_RELOCK_MS) return false;
  _relockMs = v;
  return nvsWriteUShort(NVS_KEY_RELOCK_MS, v);
}

bool Settings::setGmtOffsetSec(int32_t v) {
  // Valid range: -12h(-43200) ~ +14h(50400). The real time-zone limits.
  if (v < -43200 || v > 50400) return false;
  _gmtOffsetSec = v;
  return nvsWriteInt(NVS_KEY_GMT_OFFSET, v);
}

bool Settings::setLogLevel(uint8_t v) {
  if (v > LOG_ALL) return false;
  _logLevel = (LogLevel)v;
  return nvsWriteUChar(NVS_KEY_LOG_LEVEL, v);
}

bool Settings::setHsLogLevel(uint8_t v) {
  if (v > 2) return false;   // only 0~2 are meaningful to HomeSpan
  _hsLogLevel = v;
  return nvsWriteUChar(NVS_KEY_HS_LOG_LEVEL, v);
}

bool Settings::setLedBrightness(uint8_t v) {
  // every value 0~255 allowed
  _ledBright = v;
  return nvsWriteUChar(NVS_KEY_LED_BRIGHT, v);
}

bool Settings::setSensorEnabled(bool v) {
  _sensorEnabled = v;
  return nvsWriteBool(NVS_KEY_SENSOR_ENABLED, v);
}

bool Settings::setSensorOpenTimeoutMs(uint16_t v) {
  if (v < MIN_SENSOR_TIMEOUT || v > MAX_SENSOR_TIMEOUT) return false;
  _sensorOpenTo = v;
  return nvsWriteUShort(NVS_KEY_SENSOR_OPEN_TO, v);
}

bool Settings::setSensorStuckTimeoutMs(uint16_t v) {
  if (v < MIN_SENSOR_TIMEOUT || v > MAX_SENSOR_TIMEOUT) return false;
  _sensorStuckTo = v;
  return nvsWriteUShort(NVS_KEY_SENSOR_STUCK_TO, v);
}

bool Settings::setMailEnabled(bool v) {
  _mailEnabled = v;
  return nvsWriteBool(NVS_KEY_MAIL_ENABLED, v);
}

bool Settings::setMailFrom(const String& v) {
  if (v.length() > 100) return false;
  _mailFrom = v;
  return nvsWriteString(NVS_KEY_MAIL_FROM, v);
}

bool Settings::setMailPass(const String& v) {
  if (v.length() > 100) return false;
  _mailPass = v;
  return nvsWriteString(NVS_KEY_MAIL_PASS, v);
}

bool Settings::setMailTo(const String& v) {
  if (v.length() > 100) return false;
  _mailTo = v;
  return nvsWriteString(NVS_KEY_MAIL_TO, v);
}

bool Settings::setMailEventMask(uint8_t v) {
  _mailEvtMask = v;
  return nvsWriteUChar(NVS_KEY_MAIL_EVT_MASK, v);
}

bool Settings::setMailLastIp(const String& v) {
  if (v.length() > 32) return false;
  _mailLastIp = v;   // RAM only — not stored in NVS (for IP change detection within the boot session)
  return true;
}

bool Settings::setWebUser(const String& v) {
  if (v.length() == 0 || v.length() > 32) return false;
  _webUser = v;
  return nvsWriteString(NVS_KEY_WEB_USER, v);
}

bool Settings::setWebPass(const String& v) {
  if (v.length() < 4 || v.length() > 64) return false;
  _webPass = v;
  return nvsWriteString(NVS_KEY_WEB_PASS, v);
}
