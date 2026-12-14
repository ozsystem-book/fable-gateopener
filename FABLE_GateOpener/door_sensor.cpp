// =============================================================================
// door_sensor.cpp
// =============================================================================
#include "door_sensor.h"
#include "app_config.h"
#include "app_log.h"

// =====================================================================
// Internal state
// =====================================================================
static bool     s_available    = false;       // sensor enabled + begin done
static bool     s_stableState  = false;       // debounced state (true=OPEN)
static bool     s_rawState     = false;       // most recent raw reading
static uint32_t s_rawChangedAt = 0;           // time the raw state changed
static uint32_t s_lastChangeMs = 0;           // time the stable state changed

static DoorSensor::ChangeCallback s_callback = nullptr;

// =====================================================================
void DoorSensor::begin() {
  if (!settings.sensorEnabled()) {
    s_available = false;
    // even when unused, prevent floating - leave it in the safe INPUT_PULLUP state
    pinMode(PIN_DOOR_SENSOR, INPUT_PULLUP);
    LOGI("SENSOR", "Door sensor: DISABLED (pin %d kept INPUT_PULLUP for safety)", PIN_DOOR_SENSOR);
    return;
  }

  pinMode(PIN_DOOR_SENSOR, INPUT_PULLUP);

  // read the initial state (immediately, without debounce)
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

  // detect a raw state change
  if (raw != s_rawState) {
    s_rawState = raw;
    s_rawChangedAt = now;
    return;   // debounce starts - the stable state is not changed yet
  }

  // debounce expired + differs from the stable state → accept it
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
