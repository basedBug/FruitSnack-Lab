#include "core/safety.h"

#include "core/config.h"

namespace core {
namespace {

FaultReason faultFromSensorStatus(SensorStatus status) {
  switch (status) {
    case SensorStatus::Short: return FaultReason::SensorShort;
    case SensorStatus::Open: return FaultReason::SensorOpen;
    case SensorStatus::Range: return FaultReason::SensorRange;
    default: return FaultReason::None;
  }
}

}  // namespace

void Safety::reset() {
  active_ = FaultReason::None;
  sensorFault_ = FaultReason::None;
  overtempLatched_ = false;
  runawayLatched_ = false;
  runawayArmed_ = false;
  runawayStartMs_ = 0;
  runawayStartTempC_ = 0.0f;
}

FaultReason Safety::evaluate(const SafetyInput &input) {
  sensorFault_ = input.sensorValid ? FaultReason::None
                                   : faultFromSensorStatus(input.sensorStatus);

  if (runawayLatched_) {
    active_ = FaultReason::Runaway;
    return active_;
  }

  if (input.sensorValid) {
    if (!overtempLatched_ && input.temperatureC > input.maxTemperatureC) {
      overtempLatched_ = true;
    } else if (overtempLatched_ &&
               input.temperatureC < input.maxTemperatureC - kOvertempClearMarginC) {
      overtempLatched_ = false;
    }
  }

  if (overtempLatched_) {
    active_ = FaultReason::Overtemp;
    runawayArmed_ = false;
    return active_;
  }

  if (sensorFault_ != FaultReason::None) {
    active_ = sensorFault_;
    runawayArmed_ = false;
    return active_;
  }

  bool demand = false;
  uint32_t windowMs = kRunawayPidWindowMs;
  float minRiseC = kRunawayPidMinRiseC;

  if (input.mode == Mode::Pid) {
    demand = input.outputPct >= kRunawayPidMinOutputPct &&
             input.setpointC - input.temperatureC >= kRunawayPidMinErrorC;
    windowMs = kRunawayPidWindowMs;
    minRiseC = kRunawayPidMinRiseC;
  } else if (input.mode == Mode::Manual) {
    demand = input.outputPct >= kRunawayManualMinOutputPct &&
             input.temperatureC < kRunawayManualMaxTempC;
    windowMs = kRunawayManualWindowMs;
    minRiseC = kRunawayManualMinRiseC;
  }

  if (!demand) {
    runawayArmed_ = false;
  } else if (!runawayArmed_) {
    runawayArmed_ = true;
    runawayStartMs_ = input.nowMs;
    runawayStartTempC_ = input.temperatureC;
  } else if (input.nowMs - runawayStartMs_ >= windowMs) {
    if (input.temperatureC - runawayStartTempC_ < minRiseC) {
      runawayLatched_ = true;
      runawayArmed_ = false;
      active_ = FaultReason::Runaway;
      return active_;
    }
    runawayStartMs_ = input.nowMs;
    runawayStartTempC_ = input.temperatureC;
  }

  active_ = FaultReason::None;
  return active_;
}

}  // namespace core
