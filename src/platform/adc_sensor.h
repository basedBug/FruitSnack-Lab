#pragma once

#include <Arduino.h>

#include "core/thermistor.h"

class AdcSensor {
 public:
  void begin(uint8_t pin);
  void sample(core::AdcSample &out) const;
  uint8_t pin() const { return pin_; }

 private:
  uint8_t pin_ = 0;
};
