#include "platform/heater_pwm.h"

#include <cmath>

#include "platform/logger.h"

void HeaterPwm::begin(uint8_t pin, uint32_t frequencyHz, uint8_t resolutionBits) {
  pin_ = pin;
  bits_ = resolutionBits > 20 ? 20 : resolutionBits;
  maxCount_ = bits_ == 0 ? 0u : ((1u << bits_) - 1u);

  pinMode(pin_, OUTPUT);
  digitalWrite(pin_, LOW);

  ready_ = ledcAttach(pin_, frequencyHz, bits_);
  if (!ready_) {
    count_ = 0;
    gLogger.error("heater: LEDC attach failed, output disabled");
    return;
  }
  ledcWrite(pin_, 0);
}

uint32_t HeaterPwm::toCount(float percent) const {
  if (!ready_ || maxCount_ == 0) return 0;
  if (percent <= 0.0f) return 0;
  if (percent >= 100.0f) return maxCount_;
  const float scaled = percent / 100.0f * static_cast<float>(maxCount_);
  uint32_t count = static_cast<uint32_t>(lroundf(scaled));
  if (count > maxCount_) count = maxCount_;
  return count;
}

void HeaterPwm::setDutyPercent(float percent) {
  if (!ready_) {
    count_ = 0;
    return;
  }
  if (!std::isfinite(percent)) percent = 0.0f;
  if (percent < 0.0f) percent = 0.0f;
  if (percent > 100.0f) percent = 100.0f;
  count_ = toCount(percent);
  ledcWrite(pin_, count_);
}

void HeaterPwm::off() {
  setDutyPercent(0.0f);
}
