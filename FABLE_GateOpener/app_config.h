// =============================================================================
// app_config.h
//   FABLE GateOpener 펌웨어 전역 설정
//   - 핀맵, 타이밍 기본값, NVS 키 네임스페이스
//   - 런타임 변경 가능한 값은 Settings 클래스에서 NVS로 영속화 (app_config.cpp)
//   - 빌드타임 고정값은 #define
//
//   책 매핑:
//     - Ch 2: 개발 환경과 준비물 (FW_VERSION 등 상수)
//     - Ch 10: Settings + NVS Preferences
// =============================================================================
#pragma once

#include <Arduino.h>

// =====================================================================
// 펌웨어 메타
// =====================================================================
#define FW_NAME        "GateOpener"
#define FW_VERSION     "1.2.6"   // SNTP 직접 init(esp_sntp_*)+setenv/tzset 선적용, 표시 TZ 비의존
#define FW_BUILD_DATE  __DATE__ " " __TIME__

// =====================================================================
// HomeKit 액세서리 정보
// =====================================================================
#define HK_DISPLAY_NAME    "Hyeongwan-Door"   // mDNS 호스트 (ASCII only)
#define HK_MANUFACTURER    "OZ-Systems"
#define HK_MODEL           "ESP32S3-Lock-v1"
#define HK_CATEGORY        Category::Locks    // 홈 앱 표시 카테고리

// HomeKit Setup Code (8자리 숫자, 하이픈 없음)
// HomeSpan 내부적으로 4-3 또는 3-2-3 형식으로 표시함
//
// !!! 거부되는 코드 패턴 !!!
//   HomeKit 사양상 너무 단순한 코드는 HomeSpan이 거부하고 sketch halt:
//     - 동일 숫자 반복: 11111111, 22222222, ...
//     - 순차/역순차: 12345678, 87654321
//     - 그 외 단순 패턴
//   → "Invalid request to change Setup Code to 'XXXX'. Code too simple." 메시지
//
// !!! 9.2 Phase 2.x 보안 강화 시 변경 검토 (외부 노출 시점) !!!
//   46637726은 HomeSpan 공개 기본값이므로 실설치 보안에 부적절.
//   페어링 후엔 NVS 값이 우선 적용되므로 'S <code>' CLI 명령으로 무작위 8자리로 변경.
#define HK_DEFAULT_SETUP_CODE  "46637726"

// =====================================================================
// GPIO 핀맵 (ESP32-S3)
// =====================================================================
#define PIN_RELAY        13   // 릴레이 출력 - Active-HIGH (인터폰 단락)
#define PIN_DOOR_SENSOR  12   // 자석 reed 센서 입력 (INPUT_PULLUP)
#define PIN_STATUS_LED   48   // 온보드 RGB LED (WS2812)
#define PIN_BOOT_BTN     0    // BOOT 버튼 - 멀티펑션

// =====================================================================
// 동작 타이밍 기본값 (NVS에서 오버라이드 가능)
// =====================================================================
#define DEFAULT_PULSE_MS              500    // 인터폰 버튼 단락 시간 (ms)
// 표준시 오프셋 (UTC 기준 초 단위). KST = UTC+9 = 9*3600 = 32400.
//   초 단위로 저장하여 +5:30(인도, 19800) 같은 30분 단위 지역도 표현 가능.
//   유효 범위: -12h(-43200) ~ +14h(50400).
#define DEFAULT_GMT_OFFSET_SEC        32400
#define DEFAULT_AUTO_RELOCK_MS        5000   // Unsecured → Secured 자동 복귀 (ms, 센서 미사용 시)
#define DEFAULT_SENSOR_OPEN_TIMEOUT   10000  // 펄스 후 도어가 열리기까지 최대 대기 (ms)
#define DEFAULT_SENSOR_STUCK_TIMEOUT  20000  // 도어가 열린 채 머무는 최대 시간 (ms)

// 타이밍 안전 범위 (CLI/Web에서 set 명령 시 검증)
#define MIN_PULSE_MS         100
#define MAX_PULSE_MS         2000
#define MIN_RELOCK_MS        1000
#define MAX_RELOCK_MS        30000
#define MIN_SENSOR_TIMEOUT   3000     // 도어 센서 타임아웃 최소
#define MAX_SENSOR_TIMEOUT   60000    // 도어 센서 타임아웃 최대

// 버튼 입력 타이밍
#define BTN_DEBOUNCE_MS      50
#define BTN_LONG_PRESS_MS    5000     // 5초 길게 누름 = WiFi 자격증명 초기화
#define BTN_FACTORY_PRESS_MS 10000    // 10초 길게 누름 = 공장 초기화

// 도어 센서 디바운스 (자석 떨림 + ADC 노이즈 흡수)
#define SENSOR_DEBOUNCE_MS   100      // 새 상태가 100ms 유지돼야 인정
#define SENSOR_VERIFY_MS     1000     // CLOSING_VERIFY 단계 - 닫힘 안정화 대기

// =====================================================================
// 릴레이 극성
// =====================================================================
// Active-HIGH: SSR 일반적인 극성. ON=HIGH, OFF=LOW
// 부팅 시 LOW (도어 닫힘 상태) 보장 - Fail-Safe Open
#define RELAY_ON   HIGH
#define RELAY_OFF  LOW

// =====================================================================
// 도어 센서 극성
// =====================================================================
// INPUT_PULLUP + 자석 reed switch + GND 연결
//   닫힘 (자석 가까움) = reed 닫힘 = GND로 단락 = LOW
//   열림 (자석 멀어짐) = reed 열림 = pullup = HIGH
#define DOOR_CLOSED  LOW
#define DOOR_OPEN    HIGH

// =====================================================================
// 로그 시스템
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
#define RING_LOG_SIZE      256       // 순환 로그 버퍼 라인 수 (Web Console 로그 탭)

// =====================================================================
// 트리거 출처 enum (기획서 9.4 사전 예약 인터페이스)
// =====================================================================
// LockMechanism::trigger() 호출 시 출처 명시 → 로그에 기록
// PROXIMITY/AUTOMATION은 v1.0 미사용이지만 enum 정의는 미리
enum TriggerSource : uint8_t {
  SRC_HOMEKIT    = 0,   // 홈 앱/Siri/HAP 명령
  SRC_WEB        = 1,   // Web Console "수동 도어 오픈" 버튼
  SRC_CLI        = 2,   // 시리얼/웹 CLI unlock 명령
  SRC_BUTTON     = 3,   // 물리 BOOT 버튼 짧게 누름
  SRC_PROXIMITY  = 4,   // (예약) ESP-NOW 근접 감지 - Phase 3 주차장
  SRC_AUTOMATION = 5    // (예약) 홈 앱 자동화
};

const char* triggerSourceName(TriggerSource s);

// =====================================================================
// NVS 네임스페이스 - 마모 최소화 설계
// =====================================================================
//
// [설계 원칙 — 영속이 꼭 필요한 것만 flash에 쓴다]
//   ESP32 NVS는 키 단위가 아니라 "페이지(4KB) 단위"로 관리되고, 같은
//   namespace의 모든 키가 같은 페이지 풀을 공유한다. 자주 쓰는 키가 특정
//   페이지를 마모시키면, 같은 페이지에 얹혀 있던 "거의 안 바뀌는 중요
//   데이터"(WiFi PW 등)까지 함께 손상될 수 있다.
//
//   기존 단일 "door" namespace 구조에서, boot count/reboot history와
//   mail_last_ip 같은 고빈도 write가 WiFi 자격증명과 같은 페이지 풀을
//   공유하여, 장기 운용 시 자격증명이 통째로 유실되는 사고가 관측되었다.
//
// [해결 — 고빈도 write를 flash에서 아예 제거]
//   1) 부팅 진단(boot count, reboot reason)  → RTC_NOINIT 메모리로 이전
//                                              (sys_watchdog.cpp, NVS write 0)
//   2) mail_last_ip                          → RAM 전용 (영속 불필요)
//   3) 사용자가 저장하는 설정/자격증명만       → NVS_NS_CFG 하나에 보관
//                                              + 변경 감지 write (동일값 skip)
//
//   → 정상 운영 중 부팅 시 NVS write가 0에 수렴한다. 사용자가 설정을 실제로
//     바꿀 때만 CFG에 기록되므로, CFG 페이지 마모가 극적으로 줄어든다.
//
// [Phase별 prefix 규약 — 충돌 방지]
//   "door_*"    v1.0 본 펌웨어
//   "ota"       (예약) Phase 2 OTA
//   "proximity" (예약) Phase 3 주차장
#define NVS_NS_CFG   "door_cfg"    // 설정/자격증명 (사용자 저장값 전용)

// NVS 키 (각 16자 이내 권장)
#define NVS_KEY_PULSE_MS       "pulse_ms"
#define NVS_KEY_RELOCK_MS      "relock_ms"
#define NVS_KEY_GMT_OFFSET     "gmt_off_sec"   // 표준시 오프셋 (초, int32)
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
// mail_last_ip는 RAM 전용이 되어 NVS 키가 없음 (부팅 세션 내 IP 변경 감지용)
#define NVS_KEY_MAIL_EVT_MASK  "mail_evt_msk"   // 이벤트별 ON/OFF 비트마스크

// LED 기본 밝기
#define DEFAULT_LED_BRIGHTNESS  80

// =====================================================================
// Captive Portal AP 모드
// =====================================================================
#define AP_SSID_PREFIX       "GateOpener-"   // 뒤에 MAC 6자리 자동 추가
#define AP_PASSWORD          ""              // 빈 문자열 = 오픈 AP (설정 편의 우선)
#define AP_IP_ADDR           "192.168.4.1"
#define AP_TIMEOUT_MS        (10UL * 60UL * 1000UL)  // 10분 무활동 시 재부팅

// =====================================================================
// Settings 클래스 - NVS 영속 설정값 관리
// =====================================================================
class Settings {
public:
  void begin();                          // NVS 로드 (없으면 기본값)
  void resetToDefaults();                // 모든 값 기본값으로 (NVS에도 저장)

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

  // Setters - 값 검증 후 즉시 NVS 저장. 성공 시 true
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
  uint8_t  _hsLogLevel    = 0;                                // HomeSpan 자체 로그 - 0=운영 기본
  uint8_t  _ledBright     = DEFAULT_LED_BRIGHTNESS;
  bool     _sensorEnabled = false;
  uint16_t _sensorOpenTo  = DEFAULT_SENSOR_OPEN_TIMEOUT;
  uint16_t _sensorStuckTo = DEFAULT_SENSOR_STUCK_TIMEOUT;
  bool     _mailEnabled   = false;
  String   _mailFrom      = "";
  String   _mailPass      = "";
  String   _mailTo        = "";
  uint8_t  _mailEvtMask   = 0xFF;     // 기본 모든 이벤트 ON (사용자가 활성화하면 모두 받기)
  String   _mailLastIp    = "";
  String   _webUser       = "admin";
  String   _webPass       = "change-me";
};

// 전역 Settings 인스턴스
extern Settings settings;
