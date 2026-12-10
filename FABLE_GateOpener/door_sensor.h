// =============================================================================
// door_sensor.h
//   GPIO12에 연결된 자석 reed 센서 입력 처리
//
//   [동작]
//     - 핀: GPIO12 INPUT_PULLUP
//     - 자석 가까움 (도어 닫힘) = reed 단락 = LOW
//     - 자석 멀어짐 (도어 열림) = reed 개방 = pullup → HIGH
//
//   [디바운스]
//     - 새 raw 상태가 SENSOR_DEBOUNCE_MS(100ms) 동안 유지되어야 인정
//     - 자석 떨림, 진동, 노이즈 흡수
//
//   [사용/미사용]
//     - settings.sensorEnabled() == false면 begin() 호출되지 않음
//     - 미사용 시 GPIO12는 floating으로 두지 않고 INPUT_PULLUP 안전 상태 유지
//
//   [폴링]
//     - 메인 loop에서 매번 호출 (~수 ms 간격)
//     - 변화 감지 시 LOGI 자동 출력
//
//   책 매핑:
//     - Ch 8: DoorSensor — 자석 reed 디바운스
// =============================================================================
#pragma once

#include <Arduino.h>

class DoorSensor {
public:
  // 센서 사용/미사용 무관하게 호출 가능. 미사용 시 안전 상태로만 둠
  static void begin();

  // 매 메인 loop에서 호출. 디바운스 처리 + 변화 감지
  static void poll();

  // 디바운스된 안정 상태
  //   true  = 도어 열림 (HIGH 안정)
  //   false = 도어 닫힘 (LOW 안정)
  static bool isOpen();

  // 마지막 상태 변화 시각 (millis 기준)
  static uint32_t lastChangeMs();

  // 변화 감지 콜백 등록 (FSM에서 활용)
  //   isOpen=true: 닫힘→열림
  //   isOpen=false: 열림→닫힘
  using ChangeCallback = void(*)(bool isOpen);
  static void onChange(ChangeCallback cb);

  // 미사용 시 false 반환 - FSM에서 미사용 모드 분기용
  static bool isAvailable();
};
