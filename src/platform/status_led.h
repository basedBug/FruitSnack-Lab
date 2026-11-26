#pragma once

#include <Adafruit_NeoPixel.h>
#include <Arduino.h>

#include "core/status_pattern.h"

class StatusLed {
 public:
  StatusLed() = default;

  void begin(uint8_t pin, uint16_t count, uint8_t brightness);
  void update(const core::LedFrame &frame);
  void off();

 private:
  Adafruit_NeoPixel strip_{};
  uint16_t count_ = 0;
  uint8_t brightness_ = 32;
  uint32_t lastColor_ = 0xFFFFFFFFu;
  bool ready_ = false;
};
