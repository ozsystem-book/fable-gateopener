// =============================================================================
// app_config.cpp
//   Settings 클래스 NVS 영속화 구현
//   - Preferences (NVS) 사용, 매 set() 호출 시 즉시 flush
//   - 값 검증 실패 시 false 반환, NVS 변경 없음
// =============================================================================
#include "app_config.h"
#include <Preferences.h>

// 전역 인스턴스
Settings settings;

// 트리거 출처 → 문자열 (로그 포맷에 사용)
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
// Settings 구현
// =====================================================================
// NVS에서 값 로드. 키가 없으면 기본값 그대로 유지하고 NVS에는 저장하지 않음
// (첫 set() 시점에 처음으로 NVS에 기록됨 → 마모 최소화)
void Settings::begin() {
  // --- 설정/자격증명: NVS_NS_CFG (저빈도, 보호 대상) ---
  Preferences p;
  if (p.begin(NVS_NS_CFG, true)) {   // read-only로 먼저 시도
    _pulseMs  = p.getUShort(NVS_KEY_PULSE_MS,  DEFAULT_PULSE_MS);
    _relockMs = p.getUShort(NVS_KEY_RELOCK_MS, DEFAULT_AUTO_RELOCK_MS);
    _gmtOffsetSec = p.getInt(NVS_KEY_GMT_OFFSET, DEFAULT_GMT_OFFSET_SEC);
    _logLevel = (LogLevel)p.getUChar(NVS_KEY_LOG_LEVEL, DEFAULT_LOG_LEVEL);
    _hsLogLevel = p.getUChar(NVS_KEY_HS_LOG_LEVEL, 0);   // 0=운영 기본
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
  // (CFG namespace 자체가 없는 첫 부팅이면 위 기본값 그대로 유지)

  // mail_last_ip는 NVS에 저장하지 않는다 (RAM 전용).
  //   IP 변경 감지는 "이번 부팅 세션 안에서" 이전 통보 IP와 비교하는 용도라
  //   재부팅 후엔 어차피 부팅 통보 메일이 새로 나간다. 영속 저장이 불필요하고,
  //   부팅마다 write하던 것이 flash 마모의 원인이었으므로 제거한다.
  _mailLastIp = "";
}

// 모든 값을 기본값으로 리셋하고 NVS도 비움
void Settings::resetToDefaults() {
  // CFG(설정/자격증명) 초기화. mail_last_ip는 RAM 전용이라 NVS 대상 아님.
  // DIAG/RT namespace는 더 이상 존재하지 않는다 (진단은 RTC 메모리로 이전).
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
// 단일 키 NVS write 헬퍼 — 모두 NVS_NS_CFG namespace
// -----------------------------------------------------------------------------
// [변경 감지 write (read-before-write)]
//   Arduino Preferences::putXxx()는 값이 기존과 동일해도 무조건 flash에
//   다시 쓴다(내부적으로 기존값 비교 안 함). 설정값은 대부분 한 번 정하면
//   오래 안 바뀌므로, 매번 같은 값을 덮어쓰는 것은 순수한 마모 낭비다.
//   각 헬퍼는 먼저 현재값을 읽어 동일하면 write를 건너뛴다.
//     - flash erase/rotation 횟수 감소 → NVS 수명 연장
//     - 반환값은 "논리적으로 값이 반영됨"을 의미하므로, skip 시에도 true
// =====================================================================
static bool nvsWriteUShort(const char* key, uint16_t v) {
  Preferences p;
  if (!p.begin(NVS_NS_CFG, false)) return false;
  bool ok = true;
  if (!p.isKey(key) || p.getUShort(key, (uint16_t)(v ^ 0xFFFF)) != v) {  // 변경 시에만 write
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
  if (!p.isKey(key) || p.getInt(key, ~v) != v) {   // 변경 시에만 write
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

// mail_last_ip는 RAM 전용이 되어 NVS write 헬퍼가 필요 없다 (제거됨).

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
  // 유효 범위: -12h(-43200) ~ +14h(50400). 실존 타임존 경계.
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
  if (v > 2) return false;   // HomeSpan은 0~2만 의미 있음
  _hsLogLevel = v;
  return nvsWriteUChar(NVS_KEY_HS_LOG_LEVEL, v);
}

bool Settings::setLedBrightness(uint8_t v) {
  // 0~255 모든 값 허용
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
  _mailLastIp = v;   // RAM 전용 — NVS 저장 안 함 (부팅 세션 내 IP 변경 감지용)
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
