// =============================================================================
// boot_button.h
//   Multi-function handling of the BOOT button (GPIO0)
//   - short (< 1 s)          : door trigger (SRC_BUTTON)
//   - 5 s long press         : reset Wi-Fi credentials
//   - 10 s long press        : factory reset (settings + HAP)
//
//   [Implementation]
//     - polling, 50 ms debounce
//     - during a long press a countdown is shown on Serial
//
//   Book mapping:
//     - Ch 5: overall design (user input)
// =============================================================================
#pragma once

#include <Arduino.h>

class DevDoorLock;

class BootButton {
public:
  static void begin(DevDoorLock* lock);
  static void poll();   // called on every pass of the main loop()
};
