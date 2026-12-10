// =============================================================================
// led_ctrl.cpp
// =============================================================================
#include "led_ctrl.h"
#include "app_config.h"
#include "app_log.h"
#include "sys_watchdog.h"
#include <Adafruit_NeoPixel.h>

// =====================================================================
// 내부 상태
// =====================================================================
static Adafruit_NeoPixel s_pixel(1, PIN_STATUS_LED, NEO_GRB + NEO_KHZ800);

// 상태값은 volatile - 다른 태스크/ISR에서 setState() 가능
static volatile LedManager::State s_state    = LedManager::STATE_OFF;
static volatile uint8_t           s_brightness = 80;     // 기본 밝기 (0~255, 야간 고려 낮게)

// 일회성 blink 오버레이
static volatile bool     s_blinkActive = false;
static volatile uint8_t  s_blinkR = 0, s_blinkG = 0, s_blinkB = 0;
static volatile uint32_t s_blinkUntilMs = 0;

// 태스크 핸들 (디버그/제어용)
static TaskHandle_t s_taskHandle = nullptr;

// =====================================================================
// 헬퍼: 사인 기반 부드러운 호흡 (0~255 범위)
// =====================================================================
// tick은 ms 단위. period는 한 사이클 ms.
static uint8_t breathe(uint32_t tick, uint16_t periodMs, uint8_t minVal, uint8_t maxVal) {
  // 사인 -1~1 → 0~1 → minVal~maxVal
  float phase = (float)(tick % periodMs) / (float)periodMs;   // 0.0~1.0
  float s = sinf(phase * 2.0f * PI);                           // -1~1
  float n = (s + 1.0f) * 0.5f;                                 // 0~1
  return (uint8_t)(minVal + (maxVal - minVal) * n);
}

// 깜빡임 (square wave). dutyPct = HIGH 비율 (0~100)
// 클래스 멤버 함수와 이름 충돌 방지를 위해 blinkPhase로 명명
static bool blinkPhase(uint32_t tick, uint16_t periodMs, uint8_t dutyPct) {
  uint32_t phase = tick % periodMs;
  return phase < (periodMs * dutyPct / 100);
}

// =====================================================================
// 패턴 렌더러
// =====================================================================
void LedManager::renderFrame(State s, uint32_t tick, uint8_t& r, uint8_t& g, uint8_t& b) {
  r = g = b = 0;

  switch (s) {
    case STATE_OFF:
      break;

    case STATE_BOOT: {
      // 파랑 점진적 밝아지는 페이드인 (한 번만 - 부팅은 짧음)
      uint8_t v = breathe(tick, 1500, 0, 200);
      b = v;
      break;
    }

    case STATE_AP: {
      // 보라색 호흡 - 캡티브 포털 진행 중임을 차분히 표시
      uint8_t v = breathe(tick, 3000, 10, 120);
      r = v / 2;     // 보라 = 빨강 + 파랑 (초록 0)
      b = v;
      break;
    }

    case STATE_STA_CONN: {
      // 노랑 빠르게 깜빡 - 연결 시도 중
      if (blinkPhase(tick, 500, 50)) {
        r = 200; g = 150;
      }
      break;
    }

    case STATE_IDLE: {
      // 핑크 매우 약하게 호흡 - 정상 운영, 자기주장 최소
      // 죽전동 우리집 야간 톤에 어울리는 매우 옅은 핑크
      uint8_t v = breathe(tick, 4000, 5, 25);
      r = v;
      b = v / 3;     // 살짝 핑크 톤 (빨강 강세)
      break;
    }

    case STATE_PULSING: {
      // 초록 풀 밝기 - 도어 펄스 출력 중 (가장 화려한 순간)
      g = 255;
      break;
    }

    case STATE_UNLOCKED: {
      // 초록 디밍 호흡 - 자동 재잠금 대기 중 (펄스 끝났지만 아직 unsecured)
      uint8_t v = breathe(tick, 1500, 60, 180);
      g = v;
      break;
    }

    case STATE_BTN_HOLD: {
      // 주황 빠르게 깜빡 - 버튼 길게 누름 카운트다운 중
      if (blinkPhase(tick, 250, 50)) {
        r = 255; g = 100;
      }
      break;
    }

    case STATE_ERROR: {
      // 빨강 빠른 점멸
      if (blinkPhase(tick, 300, 50)) {
        r = 255;
      }
      break;
    }
  }
}

// =====================================================================
// 태스크 메인 루프
// =====================================================================
void LedManager::taskLoop(void* arg) {
  s_pixel.begin();
  s_pixel.show();   // 초기 OFF

  uint32_t tickStart = millis();
  const TickType_t frameDelay = pdMS_TO_TICKS(16);   // ~60Hz

  for (;;) {
    uint32_t now = millis();
    uint32_t tick = now - tickStart;

    uint8_t r, g, b;
    renderFrame(s_state, tick, r, g, b);

    // blink 오버레이 - 진행 중이면 베이스 패턴 덮어씀
    if (s_blinkActive) {
      if ((int32_t)(now - s_blinkUntilMs) < 0) {
        r = s_blinkR; g = s_blinkG; b = s_blinkB;
      } else {
        s_blinkActive = false;
      }
    }

    // 전역 밝기 적용 (선형 스케일)
    uint8_t br = s_brightness;
    r = (uint16_t)r * br / 255;
    g = (uint16_t)g * br / 255;
    b = (uint16_t)b * br / 255;

    s_pixel.setPixelColor(0, s_pixel.Color(r, g, b));
    s_pixel.show();

    // 와치독 heartbeat - LED 태스크가 살아있다는 신호
    Watchdog::heartbeatLed();

    vTaskDelay(frameDelay);
  }
}

// =====================================================================
// Public API
// =====================================================================
void LedManager::begin() {
  if (s_taskHandle) return;   // 이미 시작됨

  // NVS에 저장된 밝기 적용 (Settings::begin() 이전에 호출되어도 안전 - 기본값 사용)
  s_brightness = settings.ledBrightness();

  // 태스크 우선순위는 메인 loop(1)보다 살짝 낮게 - LED는 best-effort
  // 스택 크기는 NeoPixel show() 호출이 RMT 사용하므로 여유있게
  BaseType_t ok = xTaskCreatePinnedToCore(
    taskLoop,
    "LedTask",
    3072,
    nullptr,
    1,                  // priority
    &s_taskHandle,
    1                   // core 1 (메인 loop은 통상 core 1, 하지만 LED는 짧은 작업이라 OK)
  );

  if (ok != pdPASS) {
    LOGE("LED", "Failed to create LED task");
  } else {
    LOGI("LED", "LED task started");
  }
}

void LedManager::setState(State s) {
  if (s_state == s) return;
  s_state = s;
  LOGD("LED", "State -> %s", stateName(s));
}

void LedManager::blink(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs) {
  s_blinkR = r;
  s_blinkG = g;
  s_blinkB = b;
  s_blinkUntilMs = millis() + durationMs;
  s_blinkActive = true;
}

void LedManager::setBrightness(uint8_t b) {
  s_brightness = b;
}

const char* LedManager::stateName(State s) {
  switch (s) {
    case STATE_OFF:      return "OFF";
    case STATE_BOOT:     return "BOOT";
    case STATE_AP:       return "AP";
    case STATE_STA_CONN: return "STA_CONN";
    case STATE_IDLE:     return "IDLE";
    case STATE_PULSING:  return "PULSING";
    case STATE_UNLOCKED: return "UNLOCKED";
    case STATE_BTN_HOLD: return "BTN_HOLD";
    case STATE_ERROR:    return "ERROR";
    default:             return "?";
  }
}
