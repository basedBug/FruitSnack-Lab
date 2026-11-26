#pragma once

#include <Arduino.h>
#include <stdint.h>

class HeaterPwm {
 public:
  void begin(uint8_t pin, uint32_t frequencyHz, uint8_t resolutionBits);
  void setDutyPercent(float percent);
  void off();
  bool ready() const { return ready_; }
  uint32_t dutyCount() const { return ready_ ? count_ : 0; }
  uint32_t maxDuty() const { return maxCount_; }

 private:
  uint32_t toCount(float percent) const;

  uint8_t pin_ = 0;
  uint8_t bits_ = 0;
  uint32_t maxCount_ = 0;
  uint32_t count_ = 0;
  bool ready_ = false;
};
