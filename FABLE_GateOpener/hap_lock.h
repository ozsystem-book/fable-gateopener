// =============================================================================
// hap_lock.h
//   HomeSpan LockMechanism 서비스 구현
//
//   [동작 모드 - 센서 사용/미사용에 따라 분기]
//
//   미사용 모드 (settings.sensorEnabled() == false):
//     SECURED ──Target=0──→ PULSING ──pulseMs──→ UNSECURED ──relockMs──→ SECURED
//     (시간 기반 자동 복귀 - 기존 동작 100% 호환)
//
//   사용 모드 (settings.sensorEnabled() == true):
//     SECURED ──Target=0──→ PULSING ──pulseMs──→ WAITING_OPEN
//        WAITING_OPEN
//          ├ 센서 OPEN 감지            → OPEN
//          └ open_timeout 초과         → ERROR_NOT_OPENED ⚠️
//        OPEN
//          ├ 센서 CLOSED 감지          → CLOSING_VERIFY
//          └ stuck_timeout 초과        → STUCK_OPEN ⚠️
//        CLOSING_VERIFY (1초 안정화)
//          └ 1초 동안 CLOSED 유지      → SECURED
//        STUCK_OPEN
//          └ 센서 CLOSED 감지          → CLOSING_VERIFY (늦은 회복)
//        ERROR_NOT_OPENED
//          └ 30초 후                  → SECURED (재시도 가능 상태)
//
//   [센서 미사용 → 사용 전환 시] 재부팅 필요 (HAP DB 변경 동반)
//
//   책 매핑:
//     - Ch 4: LockMechanism 서비스의 정체
//     - Ch 7: DevDoorLock — 8-state FSM
// =============================================================================
#pragma once

#include "HomeSpan.h"
#include "app_config.h"
#include "app_log.h"

// ERROR_NOT_OPENED 상태에서 자동 복귀 시간
#define ERROR_RECOVERY_MS  30000

class DevDoorLock : public Service::LockMechanism {
public:
  enum State : uint8_t {
    ST_SECURED          = 0,    // 도어 닫힘 + 잠김 (정상 대기)
    ST_PULSING          = 1,    // 릴레이 ON 중
    ST_UNSECURED        = 2,    // 센서 미사용 모드: 자동 재잠금 카운트다운
    ST_WAITING_OPEN     = 3,    // 센서 사용: 도어 열리기 기다림
    ST_OPEN             = 4,    // 센서 사용: 도어 열림 확인됨
    ST_CLOSING_VERIFY   = 5,    // 센서 사용: 닫힘 안정화 대기
    ST_STUCK_OPEN       = 6,    // 센서 사용: 너무 오래 열림 ⚠️
    ST_ERROR_NOT_OPENED = 7     // 센서 사용: 펄스 후 안 열림 ⚠️
  };

  DevDoorLock();

  boolean update() override;
  void loop() override;

  void trigger(TriggerSource src);
  void forceRelock();

  // DoorSensor 변경 콜백에서 호출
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

  // 상태 전이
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
