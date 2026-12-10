// =============================================================================
// door_sensor.cpp
// =============================================================================
#include "door_sensor.h"
#include "app_config.h"
#include "app_log.h"

// =====================================================================
// 내부 상태
// =====================================================================
static bool     s_available    = false;       // 센서 사용함 + begin 완료
static bool     s_stableState  = false;       // 디바운스된 상태 (true=OPEN)
static bool     s_rawState     = false;       // 가장 최근 raw 읽기
static uint32_t s_rawChangedAt = 0;           // raw 상태 변경 시각
static uint32_t s_lastChangeMs = 0;           // 안정 상태 변경 시각

static DoorSensor::ChangeCallback s_callback = nullptr;

// =====================================================================
void DoorSensor::begin() {
  if (!settings.sensorEnabled()) {
    s_available = false;
    // 사용 안 하더라도 floating 방지 - 안전한 INPUT_PULLUP 상태로
    pinMode(PIN_DOOR_SENSOR, INPUT_PULLUP);
    LOGI("SENSOR", "Door sensor: DISABLED (pin %d kept INPUT_PULLUP for safety)", PIN_DOOR_SENSOR);
    return;
  }

  pinMode(PIN_DOOR_SENSOR, INPUT_PULLUP);

  // 초기 상태 읽기 (디바운스 없이 즉시)
  int initial = digitalRead(PIN_DOOR_SENSOR);
  s_stableState = (initial == DOOR_OPEN);
  s_rawState = s_stableState;
  s_rawChangedAt = millis();
  s_lastChangeMs = millis();
  s_available = true;

  LOGI("SENSOR", "Door sensor: ENABLED (pin %d), initial=%s",
       PIN_DOOR_SENSOR, s_stableState ? "OPEN" : "CLOSED");
}

// =====================================================================
void DoorSensor::poll() {
  if (!s_available) return;

  bool raw = (digitalRead(PIN_DOOR_SENSOR) == DOOR_OPEN);
  uint32_t now = millis();

  // raw 상태 변화 감지
  if (raw != s_rawState) {
    s_rawState = raw;
    s_rawChangedAt = now;
    return;   // 디바운스 시작 - 아직 안정 상태 변경 안 함
  }

  // 디바운스 만료 + 안정 상태와 다르면 → 인정
  if (raw != s_stableState && (now - s_rawChangedAt) >= SENSOR_DEBOUNCE_MS) {
    s_stableState = raw;
    s_lastChangeMs = now;

    LOGI("SENSOR", "Door %s (debounced)", raw ? "OPENED" : "CLOSED");

    if (s_callback) {
      s_callback(s_stableState);
    }
  }
}

// =====================================================================
bool DoorSensor::isOpen() {
  return s_available && s_stableState;
}

uint32_t DoorSensor::lastChangeMs() {
  return s_lastChangeMs;
}

void DoorSensor::onChange(ChangeCallback cb) {
  s_callback = cb;
}

bool DoorSensor::isAvailable() {
  return s_available;
}
