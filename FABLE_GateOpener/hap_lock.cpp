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
// HAP Current 값
// =====================================================================
//   0 = Unsecured (열림)
//   1 = Secured   (잠김)
//   2 = Jammed    (걸림 - 사용자에게 ⚠️)
//   3 = Unknown
static constexpr uint8_t HAP_UNSECURED = 0;
static constexpr uint8_t HAP_SECURED   = 1;
static constexpr uint8_t HAP_JAMMED    = 2;
static constexpr uint8_t HAP_UNKNOWN   = 3;

// =====================================================================
// 생성자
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
// HAP Current 보고값 갱신 - 상태 → HAP 매핑
// =====================================================================
//
// 사용자 인지 모델:
//   "잠김" = 도어 닫혀있고 잠긴 상태 (안심)
//   "열림" = 도어 열려있거나 잠금 해제됨 (인지해야 함)
//   "Jammed" = 비정상 (조치 필요)
//
// 매핑:
//   SECURED                → HAP_SECURED   (자물쇠 닫힌 아이콘)
//   PULSING                → HAP_UNSECURED (펄스 중 = 열리는 중)
//   UNSECURED              → HAP_UNSECURED (시간 기반 모드)
//   WAITING_OPEN           → HAP_UNSECURED (열리는 중)
//   OPEN                   → HAP_UNSECURED (실제로 열려있음)
//   CLOSING_VERIFY         → HAP_SECURED   (닫혀가는 중 - 미리 잠김 표시)
//   STUCK_OPEN             → HAP_JAMMED    (⚠️ 비정상)
//   ERROR_NOT_OPENED       → HAP_SECURED   (안 열렸으니 잠긴 상태)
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

  // 변화가 있을 때만 setVal (불필요한 HomeKit notify 방지)
  if (_current->getVal() != hapVal) {
    _current->setVal(hapVal);
  }
}

// =====================================================================
// HomeKit Target 변경 수신
// =====================================================================
boolean DevDoorLock::update() {
  // Target=0(Unsecured) 요청 = 도어 열어달라
  // Target=1(Secured)  요청 = 잠가달라 (모멘터리 시스템에선 의미 없으나 받기는 함)
  uint8_t target = _target->getNewVal();

  if (target == HAP_UNSECURED) {
    LOGI("LOCK", "[HK] Target=Unsecured (open requested)");
    trigger(SRC_HOMEKIT);
  } else {
    // Target=Secured. 이미 SECURED면 무시. 진행 중이면 강제 복귀
    LOGI("LOCK", "[HK] Target=Secured (lock requested)");
    forceRelock();
  }
  return true;
}

// =====================================================================
// 메인 폴링 - 상태별 시간/조건 검사
// =====================================================================
void DevDoorLock::loop() {
  uint32_t now = millis();
  uint32_t elapsed = now - _stateEnteredAt;

  switch (_state) {
    case ST_PULSING:
      if (elapsed >= settings.pulseMs()) {
        // 펄스 종료 - 센서 사용 여부에 따라 분기
        relayOff();
        if (DoorSensor::isAvailable()) {
          enterWaitingOpen();
        } else {
          enterUnsecured();
        }
      }
      break;

    case ST_UNSECURED:
      // 센서 미사용 모드 - 시간 만료 시 자동 SECURED
      if (elapsed >= settings.relockMs()) {
        enterSecured();
      }
      break;

    case ST_WAITING_OPEN:
      // 센서 사용 모드 - 펄스 후 N초 안에 안 열리면 ERROR
      if (elapsed >= settings.sensorOpenTimeoutMs()) {
        LOGE("LOCK", "Door did not open within %ums - interphone wiring suspected",
             (unsigned)settings.sensorOpenTimeoutMs());
        enterErrorNotOpened();
      }
      break;

    case ST_OPEN:
      // 센서 사용 모드 - 너무 오래 열려있으면 STUCK_OPEN
      if (elapsed >= settings.sensorStuckTimeoutMs()) {
        LOGE("LOCK", "Door stuck open for %ums - obstruction suspected",
             (unsigned)settings.sensorStuckTimeoutMs());
        enterStuckOpen();
      }
      break;

    case ST_CLOSING_VERIFY:
      // 1초 동안 닫힘 유지되면 SECURED 인정
      if (elapsed >= SENSOR_VERIFY_MS) {
        // 안정 상태가 여전히 CLOSED인지 다시 확인
        if (!DoorSensor::isOpen()) {
          enterSecured();
        } else {
          // 다시 열림 → OPEN으로 복귀
          LOGI("LOCK", "Closing verify failed - back to OPEN");
          enterOpen();
        }
      }
      break;

    case ST_STUCK_OPEN:
      // 시간 무관 - 센서 변화로만 빠져나감
      break;

    case ST_ERROR_NOT_OPENED:
      // 30초 후 자동 SECURED 복귀 (재시도 가능 상태)
      if (elapsed >= ERROR_RECOVERY_MS) {
        LOGI("LOCK", "Error recovery - back to SECURED for retry");
        enterSecured();
      }
      break;

    case ST_SECURED:
      // 정상 대기 - 센서 사용 모드에서 외부 열림 감지는 onSensorChange에서
      break;
  }
}

// =====================================================================
// 도어 센서 변화 콜백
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
        // 안정화 중 다시 열림 → OPEN으로
        LOGI("LOCK", "Door re-opened during verify");
        enterOpen();
      }
      break;

    case ST_SECURED:
      // 정상 대기 중 도어 열림 감지 → 누군가 안에서 열었거나 외부 침입 가능성
      // ContactSensor가 별도로 보고하므로 여기서는 LockMechanism은 변경 안 함.
      // (LockMechanism은 "잠금 메커니즘" 자체의 상태이고, 도어 열림은 별개 개념)
      if (isOpen) {
        LOGI("LOCK", "Door opened externally (manual / sensor-only event)");
      }
      break;

    default:
      break;
  }
}

// =====================================================================
// 공용 트리거 - CLI/Web/Button/HomeKit 모두 진입
// =====================================================================
void DevDoorLock::trigger(TriggerSource src) {
  // 이미 펄스 중이거나 진행 중이면 무시
  if (_state != ST_SECURED && _state != ST_ERROR_NOT_OPENED) {
    LOGI("LOCK", "trigger(%s) ignored: already in state=%s",
         triggerSourceName(src), stateName());
    return;
  }

  enterPulsing(src);
}

// =====================================================================
// 강제 재잠금 (CLI relock)
// =====================================================================
void DevDoorLock::forceRelock() {
  // 센서 미사용 모드의 UNSECURED만 의미 있음
  if (_state == ST_UNSECURED) {
    LOGI("LOCK", "Force relock requested");
    enterSecured();
  } else if (_state == ST_PULSING) {
    LOGI("LOCK", "Force relock during pulse - completing pulse first");
    // 펄스는 끝까지 진행. loop()에서 자연 전이.
  } else {
    LOGI("LOCK", "Force relock ignored: state=%s", stateName());
  }
}

// =====================================================================
// 상태 전이 메서드들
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

  // HomeKit Target도 Unsecured로 동기화 (Target과 Current 따로 보고)
  if (_target->getVal() != HAP_UNSECURED) {
    _target->setVal(HAP_UNSECURED);
  }
}

void DevDoorLock::enterUnsecured() {
  // 센서 미사용 모드 전용
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_UNSECURED, settings.relockMs());
}

void DevDoorLock::enterWaitingOpen() {
  // 센서 사용 모드 - 도어 열림 대기
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_WAITING_OPEN, settings.sensorOpenTimeoutMs());
}

void DevDoorLock::enterOpen() {
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_OPEN, settings.sensorStuckTimeoutMs());
}

void DevDoorLock::enterClosingVerify() {
  // LED는 UNLOCKED 유지 - 안정화 대기 중이라 아직 IDLE 아님
  LedManager::setState(LedManager::STATE_UNLOCKED);
  enterState(ST_CLOSING_VERIFY, SENSOR_VERIFY_MS);
}

void DevDoorLock::enterStuckOpen() {
  LedManager::setState(LedManager::STATE_ERROR);
  enterState(ST_STUCK_OPEN, 0);  // 시간 무관

  // Gmail 알림 (활성화 시)
  String body = "현관 도어가 ";
  body += String(settings.sensorStuckTimeoutMs() / 1000);
  body += "초 이상 열린 상태로 유지되고 있습니다.\r\n\r\n";
  body += "조치 권장:\r\n";
  body += "- 현관 도어가 정상적으로 닫혔는지 직접 확인\r\n";
  body += "- 경첩 또는 도어 락 기구 점검\r\n";
  body += "- 자석 센서가 위치를 벗어나지 않았는지 점검\r\n";
  Notifier::send(Notifier::EVT_DOOR_STUCK,
                 "[FABLE GateOpener] ⚠️ 도어 장기 개방 감지", body);
}

void DevDoorLock::enterErrorNotOpened() {
  LedManager::setState(LedManager::STATE_ERROR);
  enterState(ST_ERROR_NOT_OPENED, ERROR_RECOVERY_MS);
}

void DevDoorLock::enterSecured() {
  relayOff();
  LedManager::setState(LedManager::STATE_IDLE);
  // Target도 Secured로 동기화 (Current와 별개, 사용자 의도)
  if (_target->getVal() != HAP_SECURED) {
    _target->setVal(HAP_SECURED);
  }
  enterState(ST_SECURED, 0);
}

// =====================================================================
// 릴레이 직접 제어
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
// 디버그 헬퍼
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
  if (_stateDurationMs == 0) return 0;   // 시간 무관 상태
  uint32_t elapsed = millis() - _stateEnteredAt;
  return (elapsed >= _stateDurationMs) ? 0 : (_stateDurationMs - elapsed);
}
