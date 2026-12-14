// =============================================================================
// door_sensor.h
//   Handles the input of the magnetic reed sensor connected to GPIO12
//
//   [Operation]
//     - pin: GPIO12 INPUT_PULLUP
//     - magnet near (door closed) = reed shorted = LOW
//     - magnet away (door open) = reed open = pull-up → HIGH
//
//   [Debounce]
//     - a new raw state is accepted only after it holds for SENSOR_DEBOUNCE_MS (100 ms)
//     - absorbs magnet chatter, vibration and noise
//
//   [Enabled/disabled]
//     - if settings.sensorEnabled() == false, begin() is not called
//     - when unused, GPIO12 is not left floating but kept in the safe INPUT_PULLUP state
//
//   [Polling]
//     - called on every pass of the main loop (~a few ms apart)
//     - LOGI is output automatically when a change is detected
//
//   Book mapping:
//     - Ch 8: DoorSensor — magnetic reed debounce
// =============================================================================
#pragma once

#include <Arduino.h>

class DoorSensor {
public:
  // Can be called whether or not the sensor is used. When unused it only sets the safe state
  static void begin();

  // Call on every pass of the main loop. Debounce + change detection
  static void poll();

  // Debounced stable state
  //   true  = door open (HIGH stable)
  //   false = door closed (LOW stable)
  static bool isOpen();

  // Time of the last state change (millis)
  static uint32_t lastChangeMs();

  // Register a change callback (used by the FSM)
  //   isOpen=true: closed→open
  //   isOpen=false: open→closed
  using ChangeCallback = void(*)(bool isOpen);
  static void onChange(ChangeCallback cb);

  // Returns false when unused - used by the FSM's unused-mode branch
  static bool isAvailable();
};
