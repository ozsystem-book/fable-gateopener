// =============================================================================
// hap_lock.h
//   HomeSpan LockMechanism service implementation
//
//   [Operating modes - branch on whether the sensor is used]
//
//   Sensor-off mode (settings.sensorEnabled() == false):
//     SECURED ──Target=0──→ PULSING ──pulseMs──→ UNSECURED ──relockMs──→ SECURED
//     (time-based automatic return - 100% compatible with the previous behaviour)
//
//   Sensor-on mode (settings.sensorEnabled() == true):
//     SECURED ──Target=0──→ PULSING ──pulseMs──→ WAITING_OPEN
//        WAITING_OPEN
//          ├ sensor detects OPEN       → OPEN
//          └ open_timeout exceeded     → ERROR_NOT_OPENED ⚠️
//        OPEN
//          ├ sensor detects CLOSED     → CLOSING_VERIFY
//          └ stuck_timeout exceeded    → STUCK_OPEN ⚠️
//        CLOSING_VERIFY (1 s settling)
//          └ CLOSED held for 1 s       → SECURED
//        STUCK_OPEN
//          └ sensor detects CLOSED     → CLOSING_VERIFY (late recovery)
//        ERROR_NOT_OPENED
//          └ after 30 s               → SECURED (ready to retry)
//
//   [Switching the sensor from off → on] needs a reboot (it changes the HAP database)
//
//   Book mapping:
//     - Ch 4: what the LockMechanism service really is
//     - Ch 7: DevDoorLock — 8-state FSM
// =============================================================================
#pragma once

#include "HomeSpan.h"
#include "app_config.h"
#include "app_log.h"

// Automatic return time from the ERROR_NOT_OPENED state
#define ERROR_RECOVERY_MS  30000

class DevDoorLock : public Service::LockMechanism {
public:
  enum State : uint8_t {
    ST_SECURED          = 0,    // door closed + locked (normal standby)
    ST_PULSING          = 1,    // relay ON
    ST_UNSECURED        = 2,    // sensor-off mode: automatic relock countdown
    ST_WAITING_OPEN     = 3,    // sensor on: waiting for the door to open
    ST_OPEN             = 4,    // sensor on: door confirmed open
    ST_CLOSING_VERIFY   = 5,    // sensor on: waiting for the closed state to settle
    ST_STUCK_OPEN       = 6,    // sensor on: open for too long ⚠️
    ST_ERROR_NOT_OPENED = 7     // sensor on: did not open after the pulse ⚠️
  };

  DevDoorLock();

  boolean update() override;
  void loop() override;

  void trigger(TriggerSource src);
  void forceRelock();

  // Called from the DoorSensor change callback
  void onSensorChange(bool isOpen);

  State currentState() const { return _state; }
  const char* stateName() const;
  uint32_t remainingMs() const;

private:
  SpanCharacteristic* _current;
  SpanCharacteristic* _target;

  State    _state          = ST_SECURED;
  uint32_t _stateEnteredAt = 0;
  uint32_t _stateDurationMs = 0;

  // State transition
  void enterState(State s, uint32_t durationMs);
  void enterPulsing(TriggerSource src);
  void enterUnsecured();
  void enterWaitingOpen();
  void enterOpen();
  void enterClosingVerify();
  void enterStuckOpen();
  void enterErrorNotOpened();
  void enterSecured();

  void relayOn();
  void relayOff();

  void updateHapCurrent();
};
