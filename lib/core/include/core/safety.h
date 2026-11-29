// Sensor, over-temperature and thermal-runaway supervision.
#pragma once

#include <stdint.h>

#include "core/types.h"

namespace core {

struct SafetyInput {
  bool sensorValid = false;
  SensorStatus sensorStatus = SensorStatus::Range;
  float temperatureC = 0.0f;
  float setpointC = 0.0f;
  float maxTemperatureC = kDefaultMaxTemperatureC;
  float outputPct = 0.0f;
  Mode mode = Mode::Off;
  uint32_t nowMs = 0;
};

class Safety {
 public:
  Safety() = default;

  /// Evaluate the current fault state. The returned reason is latched in the
  /// object; `active()` returns the same value.
  FaultReason evaluate(const SafetyInput &input);
  FaultReason active() const { return active_; }

  /// Clear all latches. Used at boot and by unit tests.
  void reset();

 private:
  FaultReason active_ = FaultReason::None;
  FaultReason sensorFault_ = FaultReason::None;
  bool overtempLatched_ = false;
  bool runawayLatched_ = false;
  bool runawayArmed_ = false;
  uint32_t runawayStartMs_ = 0;
  float runawayStartTempC_ = 0.0f;
};

}  // namespace core
