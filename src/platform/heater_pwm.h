#pragma once

#include <Arduino.h>
#include <stdint.h>

class HeaterPwm {
 public:
  void begin(uint8_t pin, uint32_t frequencyHz, uint8_t resolutionBits);
  void setDutyPercent(float percent);
  void off();
  bool ready() const { return ready_; }
  /// True when the LEDC is attached and the rounded count is nonzero - i.e.
  /// the gate is actually being driven this period. The count itself stays
  /// inside the driver; no contract exposes it.
  bool isActive() const { return ready_ && count_ > 0; }

 private:
  uint32_t toCount(float percent) const;

  uint8_t pin_ = 0;
  uint8_t bits_ = 0;
  uint32_t maxCount_ = 0;
  uint32_t count_ = 0;
  bool ready_ = false;
};
