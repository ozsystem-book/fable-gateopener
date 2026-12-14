// =============================================================================
// led_ctrl.cpp
// =============================================================================
#include "led_ctrl.h"
#include "app_config.h"
#include "app_log.h"
#include "sys_watchdog.h"
#include <Adafruit_NeoPixel.h>

// =====================================================================
// Internal state
// =====================================================================
static Adafruit_NeoPixel s_pixel(1, PIN_STATUS_LED, NEO_GRB + NEO_KHZ800);

// The state value is volatile - setState() may come from another task/ISR
static volatile LedManager::State s_state    = LedManager::STATE_OFF;
static volatile uint8_t           s_brightness = 80;     // default brightness (0~255, kept low with night in mind)

// One-shot blink overlay
static volatile bool     s_blinkActive = false;
static volatile uint8_t  s_blinkR = 0, s_blinkG = 0, s_blinkB = 0;
static volatile uint32_t s_blinkUntilMs = 0;

// Task handle (for debug/control)
static TaskHandle_t s_taskHandle = nullptr;

// =====================================================================
// Helper: smooth sine-based breathing (0~255 range)
// =====================================================================
// tick is in ms. period is one cycle in ms.
static uint8_t breathe(uint32_t tick, uint16_t periodMs, uint8_t minVal, uint8_t maxVal) {
  // sine -1~1 → 0~1 → minVal~maxVal
  float phase = (float)(tick % periodMs) / (float)periodMs;   // 0.0~1.0
  float s = sinf(phase * 2.0f * PI);                           // -1~1
  float n = (s + 1.0f) * 0.5f;                                 // 0~1
  return (uint8_t)(minVal + (maxVal - minVal) * n);
}

// Blinking (square wave). dutyPct = HIGH ratio (0~100)
// Named blinkPhase to avoid clashing with the class member function's name
static bool blinkPhase(uint32_t tick, uint16_t periodMs, uint8_t dutyPct) {
  uint32_t phase = tick % periodMs;
  return phase < (periodMs * dutyPct / 100);
}

// =====================================================================
// Pattern renderer
// =====================================================================
void LedManager::renderFrame(State s, uint32_t tick, uint8_t& r, uint8_t& g, uint8_t& b) {
  r = g = b = 0;

  switch (s) {
    case STATE_OFF:
      break;

    case STATE_BOOT: {
      // blue fade-in that gradually brightens (once only - boot is short)
      uint8_t v = breathe(tick, 1500, 0, 200);
      b = v;
      break;
    }

    case STATE_AP: {
      // purple breathing - calmly shows the captive portal is in progress
      uint8_t v = breathe(tick, 3000, 10, 120);
      r = v / 2;     // purple = red + blue (green 0)
      b = v;
      break;
    }

    case STATE_STA_CONN: {
      // fast yellow blink - trying to connect
      if (blinkPhase(tick, 500, 50)) {
        r = 200; g = 150;
      }
      break;
    }

    case STATE_IDLE: {
      // very faint pink breathing - normal operation, minimal self-assertion
      // a very pale pink that suits the night-time tone at home
      uint8_t v = breathe(tick, 4000, 5, 25);
      r = v;
      b = v / 3;     // slightly pink tone (red emphasised)
      break;
    }

    case STATE_PULSING: {
      // green full brightness - door pulse being output (the most vivid moment)
      g = 255;
      break;
    }

    case STATE_UNLOCKED: {
      // green dimming breathing - waiting for the automatic relock (pulse ended but still unsecured)
      uint8_t v = breathe(tick, 1500, 60, 180);
      g = v;
      break;
    }

    case STATE_BTN_HOLD: {
      // fast orange blink - button long-press countdown in progress
      if (blinkPhase(tick, 250, 50)) {
        r = 255; g = 100;
      }
      break;
    }

    case STATE_ERROR: {
      // fast red flashing
      if (blinkPhase(tick, 300, 50)) {
        r = 255;
      }
      break;
    }
  }
}

// =====================================================================
// Task main loop
// =====================================================================
void LedManager::taskLoop(void* arg) {
  s_pixel.begin();
  s_pixel.show();   // initially OFF

  uint32_t tickStart = millis();
  const TickType_t frameDelay = pdMS_TO_TICKS(16);   // ~60Hz

  for (;;) {
    uint32_t now = millis();
    uint32_t tick = now - tickStart;

    uint8_t r, g, b;
    renderFrame(s_state, tick, r, g, b);

    // blink overlay - if in progress it overrides the base pattern
    if (s_blinkActive) {
      if ((int32_t)(now - s_blinkUntilMs) < 0) {
        r = s_blinkR; g = s_blinkG; b = s_blinkB;
      } else {
        s_blinkActive = false;
      }
    }

    // apply the global brightness (linear scale)
    uint8_t br = s_brightness;
    r = (uint16_t)r * br / 255;
    g = (uint16_t)g * br / 255;
    b = (uint16_t)b * br / 255;

    s_pixel.setPixelColor(0, s_pixel.Color(r, g, b));
    s_pixel.show();

    // watchdog heartbeat - signals that the LED task is alive
    Watchdog::heartbeatLed();

    vTaskDelay(frameDelay);
  }
}

// =====================================================================
// Public API
// =====================================================================
void LedManager::begin() {
  if (s_taskHandle) return;   // already started

  // Apply the brightness stored in NVS (safe even if called before Settings::begin() - uses the default)
  s_brightness = settings.ledBrightness();

  // Task priority slightly below the main loop (1) - the LED is best-effort
  // Generous stack size, since the NeoPixel show() call uses RMT
  BaseType_t ok = xTaskCreatePinnedToCore(
    taskLoop,
    "LedTask",
    3072,
    nullptr,
    1,                  // priority
    &s_taskHandle,
    1                   // core 1 (the main loop usually runs on core 1, but the LED work is short, so OK)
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
