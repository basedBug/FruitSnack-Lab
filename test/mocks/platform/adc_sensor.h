// Host shadow for src/platform/adc_sensor.h. The real driver talks to the
// ADC; the shadow hands the thermistor a fixture voltage, so the controller
// tests can present healthy, shorted, open and hot probes by changing two
// numbers. Dumb by design: nothing is computed here.
#pragma once

#include <Arduino.h>

#include "core/thermistor.h"

struct FakeAdc {
  float millivolts = 0.0f;
  uint16_t raw = 0;
};

inline FakeAdc g_mockAdc;

class AdcSensor {
 public:
  void begin(uint8_t pin) { (void)pin; }

  void sample(core::AdcSample &out) const {
    out.millivolts = g_mockAdc.millivolts;
    out.raw = g_mockAdc.raw;
  }
};
