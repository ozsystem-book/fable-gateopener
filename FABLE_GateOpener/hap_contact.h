// =============================================================================
// hap_contact.h
//   HomeKit ContactSensor 서비스 - 도어 개폐 상태를 홈 앱에 노출
//
//   [HomeKit 표시]
//     ContactSensorState characteristic
//       0 = ContactDetected     (자석 가까움 - 닫힘)
//       1 = ContactNotDetected  (자석 멀어짐 - 열림)
//
//   [생성 조건]
//     settings.sensorEnabled() == true 일 때만 SpanAccessory에 추가
//
//   [업데이트]
//     DoorSensor::onChange 콜백에서 update() 호출
//
//   책 매핑:
//     - Ch 4: LockMechanism 서비스의 정체 (보조 ContactSensor)
// =============================================================================
#pragma once

#include "HomeSpan.h"
#include "app_log.h"

class DevContactSensor : public Service::ContactSensor {
public:
  DevContactSensor() : Service::ContactSensor() {
    _state = new Characteristic::ContactSensorState(0);   // 초기 닫힘
    LOGI("CSNS", "ContactSensor service created");
  }

  // DoorSensor가 호출 - 도어 상태 변화 시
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
