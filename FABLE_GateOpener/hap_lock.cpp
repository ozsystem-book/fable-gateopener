// =============================================================================
// hap_lock.cpp
// =============================================================================
#include "hap_lock.h"
#include "app_config.h"
#include "app_log.h"
#include "led_ctrl.h"
#include "door_sensor.h"
#include "mail_notifier.h"

// =====================================================================
// HAP Current values
// =====================================================================
//   0 = Unsecured (open)
//   1 = Secured   (locked)
//   2 = Jammed    (stuck - ⚠️ to the user)
//   3 = Unknown
static constexpr uint8_t HAP_UNSECURED = 0;
static constexpr uint8_t HAP_SECURED   = 1;
static constexpr uint8_t HAP_JAMMED    = 2;
static constexpr uint8_t HAP_UNKNOWN   = 3;

// =====================================================================
// Constructor
// =====================================================================
DevDoorLock::DevDoorLock() : Service::LockMechanism() {
  _current = new Characteristic::LockCurrentState(HAP_SECURED);
  _target  = new Characteristic::LockTargetState(HAP_SECURED);

  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, RELAY_OFF);

  _state = ST_SECURED;
  _stateEnteredAt = millis();
  _stateDurationMs = 0;

  LedManager::setState(LedManager::STATE_IDLE);

  LOGI("LOCK", "Initialized: state=SECURED, relay=OFF, sensor=%s",
       DoorSensor::isAvailable() ? "ENABLED" : "DISABLED");
}

// =====================================================================
// Update the HAP Current report value - state → HAP mapping
// =====================================================================
//
// The user's mental model:
//   "Locked" = door shut and locked (reassuring)
//   "Unlocked" = door open or unlocked (should be noticed)
//   "Jammed" = abnormal (action needed)
//
// Mapping:
//   SECURED                → HAP_SECURED   (closed padlock icon)
//   PULSING                → HAP_UNSECURED (pulsing = opening)
//   UNSECURED              → HAP_UNSECURED (time-based mode)
//   WAITING_OPEN           → HAP_UNSECURED (opening)
//   OPEN                   → HAP_UNSECURED (actually open)
//   CLOSING_VERIFY         → HAP_SECURED   (closing - show locked early)
//   STUCK_OPEN             → HAP_JAMMED    (⚠️ abnormal)
//   ERROR_NOT_OPENED       → HAP_SECURED   (it did not open, so locked)
void DevDoorLock::updateHapCurrent() {
  uint8_t hapVal = HAP_SECURED;
  switch (_state) {
    case ST_SECURED:
    case ST_CLOSING_VERIFY:
    case ST_ERROR_NOT_OPENED:
      hapVal = HAP_SECURED;
      break;

    case ST_PULSING:
    case ST_UNSECURED:
    case ST_WAITING_OPEN:
    case ST_OPEN:
      hapVal = HAP_UNSECURED;
      break;

    case ST_STUCK_OPEN:
      hapVal = HAP_JAMMED;
      break;
  }

  // setVal only when something changed (avoids needless HomeKit notifies)
  if (_current->getVal() != hapVal) {
    _current->setVal(hapVal);
  }
}

// =====================================================================
// Receive a HomeKit Target change
// =====================================================================
boolean DevDoorLock::update() {
  // Target=0 (Unsecured) request = please open the door
  // Target=1 (Secured)  request = please lock (meaningless on a momentary system, but accepted)
  uint8_t target = _target->getNewVal();

  if (target == HAP_UNSECURED) {
    LOGI("LOCK", "[HK] Target=Unsecured (open requested)");
    trigger(SRC_HOMEKIT);
  } else {
    // Target=Secured. Ignore if already SECURED. If in progress, force a return
    LOGI("LOCK", "[HK] Target=Secured (lock requested)");
    forceRelock();
  }
  return true;
}

// =====================================================================
// Main polling - per-state time/condition checks
// =====================================================================
void DevDoorLock::loop() {
  uint32_t now = millis();
  uint32_t elapsed = now - _stateEnteredAt;

  switch (_state) {
    case ST_PULSING:
      if (elapsed >= settings.pulseMs()) {
        // pulse ended - branch on whether the sensor is used
        relayOff();
        if (DoorSensor::isAvailable()) {
          enterWaitingOpen();
        } else {
          enterUnsecured();
        }
      }
      break;

    case ST_UNSECURED:
      // sensor-off mode - automatic SECURED when the time expires
      if (elapsed >= settings.relockMs()) {
        enterSecured();
      }
      break;

    case ST_WAITING_OPEN:
      // sensor-on mode - ERROR if it does not open within N s after the pulse
      if (elapsed >= settings.sensorOpenTimeoutMs()) {
        LOGE("LOCK", "Door did not open within %ums - interphone wiring suspected",
             (unsigned)settings.sensorOpenTimeoutMs());
        enterErrorNotOpened();
      }
      break;

    case ST_OPEN:
      // sensor-on mode - STUCK_OPEN if open for too long
      if (elapsed >= settings.sensorStuckTimeoutMs()) {
        LOGE("LOCK", "Door stuck open for %ums - obstruction suspected",
             (unsigned)settings.sensorStuckTimeoutMs());
        enterStuckOpen();
      }
      break;

    case ST_CLOSING_VERIFY:
      // accept SECURED once closed is held for 1 s
      if (elapsed >= SENSOR_VERIFY_MS) {
        // check again that the stable state is still CLOSED
        if (!DoorSensor::isOpen()) {
          enterSecured();
        } else {
          // opened again → back to OPEN
          LOGI("LOCK", "Closing verify failed - back to OPEN");
          enterOpen();
        }
      }
      break;

    case ST_STUCK_OPEN:
      // independent of time - left only by a sensor change
      break;

    case ST_ERROR_NOT_OPENED:
      // automatic return to SECURED after 30 s (ready to retry)
      if (elapsed >= ERROR_RECOVERY_MS) {
        LOGI("LOCK", "Error recovery - back to SECURED for retry");
        enterSecured();
      }
      break;

    case ST_SECURED:
      // normal standby - in sensor-on mode an external opening is detected in onSensorChange
      break;
  }
}

// =====================================================================
// Door sensor change callback
// =====================================================================
void DevDoorLock::onSensorChange(bool isOpen) {
  if (!DoorSensor::isAvailable()) return;

  switch (_state) {
    case ST_WAITING_OPEN:
      if (isOpen) {
        LOGI("LOCK", "Door opened - WAITING_OPEN -> OPEN");
        enterOpen();
      }
      break;

    case ST_OPEN:
      if (!isOpen) {
        LOGI("LOCK", "Door closing detected - OPEN -> CLOSING_VERIFY");
        enterClosingVerify();
      }
      break;

    case ST_STUCK_OPEN:
      if (!isOpen) {
        LOGI("LOCK", "Door late close - STUCK_OPEN -> CLOSING_VERIFY");
        enterClosingVerify();
      }
      break;

    case ST_CLOSING_VERIFY:
      if (isOpen) {
        // opened again while settling → to OPEN
        LOGI("LOCK", "Door re-opened during verify");
        enterOpen();
      }
      break;

    case ST_SECURED:
      // door opening detected during normal standby → someone opened it from inside, or possible intrusion
      // The ContactSensor reports it separately, so LockMechanism is not changed here.
      // (LockMechanism is the state of the "locking mechanism" itself; the door being open is a separate concept)
      if (isOpen) {
        LOGI("LOCK", "Door opened externally (manual / sensor-only event)");
      }
      break;

    default:
      break;
  }
}

// =====================================================================
// Common trigger - the entry point for CLI/Web/Button/HomeKit
// =====================================================================
void DevDoorLock::trigger(TriggerSource src) {
  // ignore if already pulsing or in progress
  if (_state != ST_SECURED && _state != ST_ERROR_NOT_OPENED) {
    LOGI("LOCK", "trigger(%s) ignored: already in state=%s",
         triggerSourceName(src), stateName());
    return;
  }

  enterPulsing(src);
}

// =====================================================================
// Forced relock (CLI relock)
// =====================================================================
void DevDoorLock::forceRelock() {
  // only meaningful for UNSECURED in sensor-off mode
  if (_state == ST_UNSECURED) {
    LOGI("LOCK", "Force relock requested");
    enterSecured();
  } else if (_state == ST_PULSING) {
    LOGI("LOCK", "Force relock during pulse - completing pulse first");
    // the pulse runs to the end. loop() makes the natural transition.
  } else {
    LOGI("LOCK", "Force relock ignored: state=%s", stateName());
  }
}

// =====================================================================
// State transition methods
// =====================================================================
void DevDoorLock::enterState(State s, uint32_t durationMs) {
  _state = s;
  _stateEnteredAt = millis();
  _stateDurationMs = durationMs;
  LOGI("LOCK", "State -> %s (duration=%ums)", stateName(), (unsigned)durationMs);
  updateHapCurrent();
}

void DevDoorLock::enterPulsing(TriggerSource src) {
  LOGI("LOCK", "[TRIGGER] src=%s action=Unlock pulse=%ums",
       triggerSourceName(src), (unsigned)settings.pulseMs());

  relayOn();
  LedManager::setState(LedManager::STATE_PULSING);
  enterState(ST_PULSING, settings.pulseMs());

  // Sync the HomeKit Target to Unsecured too (Target and Current are reported separately)
  if (_target->getVal() != HAP_UNSECURED) {
    _target->setVal(HAP_UNSECURED);
  }
}

void DevDoorLock::enterUnsecured() {
  // sensor-off mode only
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_UNSECURED, settings.relockMs());
}

void DevDoorLock::enterWaitingOpen() {
  // sensor-on mode - wait for the door to open
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_WAITING_OPEN, settings.sensorOpenTimeoutMs());
}

void DevDoorLock::enterOpen() {
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_OPEN, settings.sensorStuckTimeoutMs());
}

void DevDoorLock::enterClosingVerify() {
  // the LED stays UNLOCKED - still settling, so not IDLE yet
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_CLOSING_VERIFY, SENSOR_VERIFY_MS);
}

void DevDoorLock::enterStuckOpen() {
  LedManager::setState(LedManager::STATE_ERROR);
  enterState(ST_STUCK_OPEN, 0);  // independent of time

  // Gmail notice (when enabled)
  String body = "The entry door has been left open for more than ";
  body += String(settings.sensorStuckTimeoutMs() / 1000);
  body += " seconds.\r\n\r\n";
  body += "Recommended actions:\r\n";
  body += "- Check in person that the entry door has closed properly\r\n";
  body += "- Inspect the hinges or the door lock mechanism\r\n";
  body += "- Check that the magnetic sensor has not moved out of position\r\n";
  Notifier::send(Notifier::EVT_DOOR_STUCK,
                 "[FABLE GateOpener] ⚠️ Door left open", body);
}

void DevDoorLock::enterErrorNotOpened() {
  LedManager::setState(LedManager::STATE_ERROR);
  enterState(ST_ERROR_NOT_OPENED, ERROR_RECOVERY_MS);
}

void DevDoorLock::enterSecured() {
  relayOff();
  LedManager::setState(LedManager::STATE_IDLE);
  // Sync the Target to Secured too (separate from Current; the user's intent)
  if (_target->getVal() != HAP_SECURED) {
    _target->setVal(HAP_SECURED);
  }
  enterState(ST_SECURED, 0);
}

// =====================================================================
// Direct relay control
// =====================================================================
void DevDoorLock::relayOn() {
  digitalWrite(PIN_RELAY, RELAY_ON);
  LOGD("LOCK", "Relay ON (pin %d)", PIN_RELAY);
}

void DevDoorLock::relayOff() {
  digitalWrite(PIN_RELAY, RELAY_OFF);
  LOGD("LOCK", "Relay OFF (pin %d)", PIN_RELAY);
}

// =====================================================================
// Debug helpers
// =====================================================================
const char* DevDoorLock::stateName() const {
  switch (_state) {
    case ST_SECURED:          return "SECURED";
    case ST_PULSING:          return "PULSING";
    case ST_UNSECURED:        return "UNSECURED";
    case ST_WAITING_OPEN:     return "WAITING_OPEN";
    case ST_OPEN:             return "OPEN";
    case ST_CLOSING_VERIFY:   return "CLOSING_VERIFY";
    case ST_STUCK_OPEN:       return "STUCK_OPEN";
    case ST_ERROR_NOT_OPENED: return "ERROR_NOT_OPENED";
    default:                  return "?";
  }
}

uint32_t DevDoorLock::remainingMs() const {
  if (_stateDurationMs == 0) return 0;   // a state independent of time
  uint32_t elapsed = millis() - _stateEnteredAt;
  return (elapsed >= _stateDurationMs) ? 0 : (_stateDurationMs - elapsed);
}
