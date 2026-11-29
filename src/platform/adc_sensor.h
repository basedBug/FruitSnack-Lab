#pragma once

#include <Arduino.h>

#include "core/thermistor.h"

class AdcSensor {
 public:
  void begin(uint8_t pin);
  void sample(core::AdcSample &out) const;

 private:
  uint8_t pin_ = 0;
};
