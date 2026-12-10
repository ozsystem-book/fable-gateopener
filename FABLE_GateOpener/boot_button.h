// =============================================================================
// boot_button.h
//   BOOT 버튼(GPIO0) 멀티펑션 처리
//   - 짧게(< 1초)            : 도어 트리거 (SRC_BUTTON)
//   - 5초 길게               : WiFi 자격증명 초기화
//   - 10초 길게              : 공장 초기화 (settings + HAP)
//
//   [구현]
//     - 폴링 방식, debounce 50ms
//     - 길게 누름 진행 중에는 시리얼에 카운트다운 표시
//
//   책 매핑:
//     - Ch 5: 전체 설계 (사용자 입력)
// =============================================================================
#pragma once

#include <Arduino.h>

class DevDoorLock;

class BootButton {
public:
  static void begin(DevDoorLock* lock);
  static void poll();   // main loop()에서 매번 호출
};
