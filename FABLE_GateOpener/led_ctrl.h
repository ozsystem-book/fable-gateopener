// =============================================================================
// led_ctrl.h
//   Status RGB LED manager (WS2812 / NeoPixel, single pixel)
//
//   [Operation]
//     - renders patterns while polling at 60 Hz in a separate FreeRTOS task
//     - independent of the main loop() → no LED glitches even while HomeSpan/Web are busy
//     - a state change is just one setState() call (atomic, no mutex needed)
//
//   [State → visual pattern mapping]
//     STATE_BOOT       blue dimming fade-in (boot in progress)
//     STATE_AP         purple slow breathing (captive portal mode)
//     STATE_STA_CONN   fast yellow blinking (trying to connect to Wi-Fi)
//     STATE_IDLE       very faint pink dimming (normal standby - minimal self-assertion)
//     STATE_PULSING    green full brightness (pulse being output)
//     STATE_UNLOCKED   green dimming (waiting for the automatic relock)
//     STATE_BTN_HOLD   fast orange blinking (button long press in progress)
//     STATE_ERROR      fast red flashing (error)
//     STATE_OFF        off
//
//   [Dependencies]
//     - Adafruit NeoPixel library (install from the Library Manager)
//
//   [Phase 3 compatibility]
//     an RSSI proximity visualisation can be added with the same manager (just extend the state enum)
//
//   Book mapping:
//     - Ch 14: LedManager — 9 WS2812 patterns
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

  // Start the task. Call exactly once, anywhere in setup()
  static void begin();

  // Change the state (callable from anywhere in the main loop, no task synchronisation needed)
  static void setState(State s);

  // One-shot blink (briefly show another colour while keeping the current state - future extension)
  // (reserved: for patterns to be added later)
  static void blink(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs);

  // Global brightness (0~255). Lowering it at night is recommended
  static void setBrightness(uint8_t b);

  // Debug - name of the current state
  static const char* stateName(State s);

private:
  // FreeRTOS task function
  static void taskLoop(void* arg);

  // Pattern renderer - called every frame to decide (r,g,b)
  static void renderFrame(State s, uint32_t tick, uint8_t& r, uint8_t& g, uint8_t& b);
};
