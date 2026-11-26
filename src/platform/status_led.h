#pragma once

#include <Adafruit_NeoPixel.h>
#include <Arduino.h>

#include "app/config.h"
#include "core/status_pattern.h"

class StatusLed {
 public:
  void begin();
  void update(const core::LedFrame &frame);
  void off();

 private:
  // Use the (count, pin, type) constructor: on ESP-IDF 5 it calls espInit(),
  // which creates the mutex espShow() needs. The default constructor leaves
  // that mutex null, making show() a silent no-op.
  Adafruit_NeoPixel strip_{STATUS_LED_COUNT,
                          static_cast<int16_t>(PIN_STATUS_LED),
                          NEO_GRB + NEO_KHZ800};
  uint32_t lastColor_ = 0xFFFFFFFFu;
  bool ready_ = false;
};
