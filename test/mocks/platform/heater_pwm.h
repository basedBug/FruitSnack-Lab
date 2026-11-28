// Host shadow for src/platform/heater_pwm.h. The real driver programs LEDC;
// the shadow records what the controller commanded. The one piece of real
// logic mirrored here is the count conversion lround(pct * maxCount / 100),
// identical to heater_pwm.cpp; tests assert the controller's use of the
// numbers, not the conversion itself.
#pragma once

#include <Arduino.h>
#include <stdint.h>

#include <cmath>

struct FakeHeaterPwm {
  bool ready = false;
  float lastPercent = 0.0f;
  uint32_t count = 0;
  uint32_t offCalls = 0;
  uint8_t bits = 8;
  uint32_t maxCount = 255;
};

inline FakeHeaterPwm g_mockHeater;

class HeaterPwm {
 public:
  void begin(uint8_t pin, uint32_t frequencyHz, uint8_t resolutionBits) {
    (void)pin;
    (void)frequencyHz;
    g_mockHeater.bits = resolutionBits;
    g_mockHeater.maxCount = (1u << resolutionBits) - 1u;
    g_mockHeater.ready = true;
    g_mockHeater.count = 0;
  }

  void setDutyPercent(float percent) {
    g_mockHeater.lastPercent = percent;
    g_mockHeater.count = static_cast<uint32_t>(std::lround(
        percent * static_cast<float>(g_mockHeater.maxCount) / 100.0f));
  }

  void off() {
    ++g_mockHeater.offCalls;
    g_mockHeater.count = 0;
  }

  bool ready() const { return g_mockHeater.ready; }

  uint32_t dutyCount() const { return g_mockHeater.ready ? g_mockHeater.count : 0; }
};
