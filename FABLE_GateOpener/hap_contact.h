// =============================================================================
// hap_contact.h
//   HomeKit ContactSensor service - exposes the door open/closed state to the Home app
//
//   [HomeKit display]
//     ContactSensorState characteristic
//       0 = ContactDetected     (magnet near - closed)
//       1 = ContactNotDetected  (magnet away - open)
//
//   [Creation condition]
//     added to the SpanAccessory only when settings.sensorEnabled() == true
//
//   [Update]
//     update() is called from the DoorSensor::onChange callback
//
//   Book mapping:
//     - Ch 4: what the LockMechanism service really is (auxiliary ContactSensor)
// =============================================================================
#pragma once

#include "HomeSpan.h"
#include "app_log.h"

class DevContactSensor : public Service::ContactSensor {
public:
  DevContactSensor() : Service::ContactSensor() {
    _state = new Characteristic::ContactSensorState(0);   // initially closed
    LOGI("CSNS", "ContactSensor service created");
  }

  // called by DoorSensor - when the door state changes
  void update(bool isOpen) {
    uint8_t hapVal = isOpen ? 1 : 0;
    if (_state->getVal() != hapVal) {
      _state->setVal(hapVal);
      LOGI("CSNS", "HomeKit notified: ContactSensor=%s", isOpen ? "Open" : "Closed");
    }
  }

private:
  SpanCharacteristic* _state;
};
