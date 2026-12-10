// =============================================================================
// led_ctrl.h
//   상태 표시 RGB LED 매니저 (WS2812 / NeoPixel 단일 픽셀)
//
//   [동작]
//     - 별도 FreeRTOS 태스크에서 60Hz 폴링하며 패턴 렌더링
//     - 메인 loop()와 독립적 → HomeSpan/Web 처리 중에도 LED 효과 끊김 없음
//     - 상태 변경은 setState() 한 줄 호출만 (atomic, mutex 불필요)
//
//   [상태 → 시각 패턴 매핑]
//     STATE_BOOT       파란색 디밍 페이드인 (부팅 진행 표시)
//     STATE_AP         보라색 천천히 호흡 (캡티브 포털 모드)
//     STATE_STA_CONN   노랑 빠르게 깜빡임 (WiFi 연결 시도 중)
//     STATE_IDLE       핑크 매우 약하게 디밍 (정상 대기 - 최소 자기주장)
//     STATE_PULSING    초록 풀 밝기 (펄스 송출 중)
//     STATE_UNLOCKED   초록 디밍 (자동 재잠금 대기 중)
//     STATE_BTN_HOLD   주황 빠르게 깜빡임 (버튼 길게 누름 진행 중)
//     STATE_ERROR      빨강 빠른 점멸 (오류)
//     STATE_OFF        꺼짐
//
//   [의존성]
//     - Adafruit NeoPixel 라이브러리 (라이브러리 매니저에서 설치)
//
//   [Phase 3 호환성]
//     RSSI 근접도 시각화도 동일 매니저로 추가 가능 (state enum만 늘리면 됨)
//
//   책 매핑:
//     - Ch 14: LedManager — WS2812 9개 패턴
// =============================================================================
#pragma once

#include <Arduino.h>

class LedManager {
public:
  enum State : uint8_t {
    STATE_OFF       = 0,
    STATE_BOOT      = 1,
    STATE_AP        = 2,
    STATE_STA_CONN  = 3,
    STATE_IDLE      = 4,
    STATE_PULSING   = 5,
    STATE_UNLOCKED  = 6,
    STATE_BTN_HOLD  = 7,
    STATE_ERROR     = 8,
  };

  // 태스크 시작. setup() 어디든 한 번만 호출
  static void begin();

  // 상태 변경 (메인 loop 어디서든 호출 가능, 태스크 동기화 불필요)
  static void setState(State s);

  // 일회성 깜빡임 (현재 상태 유지하면서 잠깐 다른 색 표시 - 향후 확장)
  // (예약: 향후 추가 패턴용)
  static void blink(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs);

  // 전역 밝기 조정 (0~255). 야간엔 낮춰 사용 권장
  static void setBrightness(uint8_t b);

  // 디버그 - 현재 상태 이름
  static const char* stateName(State s);

private:
  // FreeRTOS 태스크 함수
  static void taskLoop(void* arg);

  // 패턴 렌더러 - 매 프레임 호출되어 (r,g,b) 결정
  static void renderFrame(State s, uint32_t tick, uint8_t& r, uint8_t& g, uint8_t& b);
};
