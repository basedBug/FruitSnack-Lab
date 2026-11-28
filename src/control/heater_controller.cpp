#include "control/heater_controller.h"

#include <cmath>

#include "core/math.h"
#include "platform/logger.h"

namespace {

core::NtcConfig ntcConfigFromSettings(const core::Settings &settings) {
  core::NtcConfig config;
  config.offsetC = settings.sensorOffsetC;
  config.pullupOhms = settings.ntcPullupOhms;
  return config;
}

}  // namespace

void HeaterController::begin(const core::Settings &settings, uint8_t ntcPin,
                             uint8_t heaterPin, uint32_t pwmFrequencyHz,
                             uint8_t pwmBits) {
  settings_ = settings;
  core::sanitizeSettings(settings_);
  setpointC_ = settings_.setpointC;
  manualDutyPct_ = 0.0f;
  outputPct_ = 0.0f;
  dutyCount_ = 0.0f;
  heaterOn_ = false;
  mode_ = core::Mode::Off;
  phase_ = core::Phase::Off;
  fault_ = core::FaultReason::None;
  safety_.reset();
  // begin() promises a fresh controller: carry nothing over from a previous
  // session. (The firmware calls this once at boot, but the host suite pins
  // the reset semantics too.)
  stateSeq_ = 0;
  telemetry_.clear();

  thermistor_.setConfig(ntcConfigFromSettings(settings_));
  adc_.begin(ntcPin);
  heater_.begin(heaterPin, pwmFrequencyHz, pwmBits);
  pwmReady_ = heater_.ready();

  pid_.configure(settings_.gains);
  pid_.setOutputLimit(settings_.outputLimitPct);
  pid_.setSampleTimeMs(core::kControlPeriodMs);
  pid_.reset();
  pid_.setAutomatic(false);

  lastTelemetryMs_ = millis();
  haveTelemetry_ = false;
  hzWindowMs_ = lastTelemetryMs_;
  hzCount_ = 0;
  loopHz_ = 0;

  gLogger.info("control: ntc=GPIO%u heater=GPIO%u pwm=%luHz/%ubit",
               static_cast<unsigned>(ntcPin), static_cast<unsigned>(heaterPin),
               static_cast<unsigned long>(pwmFrequencyHz),
               static_cast<unsigned>(pwmBits));
}

void HeaterController::applySettings(const core::Settings &settings) {
  core::Settings clean = settings;
  core::sanitizeSettings(clean);
  settings_ = clean;
  setpointC_ = core::clampf(settings_.setpointC, core::kMinSetpointC,
                            settings_.maxTemperatureC);
  settings_.setpointC = setpointC_;
  manualDutyPct_ = core::clampf(manualDutyPct_, 0.0f, 100.0f);

  thermistor_.setConfig(ntcConfigFromSettings(settings_));
  // No pid reset here: the flip below arms the next automatic transition to
  // re-seed the integrator from the live output, so a config write while
  // holding temperature does not cost an integrator rebuild.
  pid_.configure(settings_.gains);
  pid_.setOutputLimit(settings_.outputLimitPct);
  pid_.setAutomatic(false);
}

void HeaterController::handle(const core::Command &command) {
  switch (command.type) {
    case core::Command::Type::SetMode: {
      const core::Mode target = command.mode;
      if (target != core::Mode::Off) {
        if (!pwmReady_) {
          gLogger.warn("mode refused: pwm output is not ready");
          return;
        }
        if (safety_.active() != core::FaultReason::None) {
          gLogger.warn("mode refused: %s", core::faultName(safety_.active()));
          return;
        }
      }
      if (target != mode_) {
        mode_ = target;
        pid_.reset();
        pid_.setAutomatic(false);
        if (mode_ == core::Mode::Off) {
          heater_.off();
          outputPct_ = 0.0f;
        }
        gLogger.info("mode: %s", core::modeName(mode_));
      }
      break;
    }
    case core::Command::Type::SetSetpoint:
      setpointC_ =
          core::clampf(std::isfinite(command.value) ? command.value : 0.0f,
                       core::kMinSetpointC, settings_.maxTemperatureC);
      settings_.setpointC = setpointC_;
      break;

    case core::Command::Type::SetManualDuty:
      manualDutyPct_ = core::clampf(
          std::isfinite(command.value) ? command.value : 0.0f, 0.0f, 100.0f);
      break;

    case core::Command::Type::SetGains:
      settings_.gains = command.gains;
      core::sanitizeSettings(settings_);
      // Bumpless retune: keep the live state and arm the next transition to
      // re-seed from the current output. configure() only resets for a zero
      // ki, where there is no integrator to keep.
      pid_.configure(settings_.gains);
      pid_.setAutomatic(false);
      break;

    case core::Command::Type::ApplySettings:
      applySettings(command.settings);
      break;

    case core::Command::Type::ClearTelemetry:
      clearTelemetry();
      break;
  }
}

void HeaterController::update(uint32_t nowMs) {
  core::AdcSample samples[core::kThermistorSamplesPerCycle];
  for (size_t i = 0; i < core::kThermistorSamplesPerCycle; ++i) {
    adc_.sample(samples[i]);
  }
  reading_ = thermistor_.process(samples, core::kThermistorSamplesPerCycle);

  core::SafetyInput safetyInput;
  safetyInput.sensorValid = reading_.valid;
  safetyInput.sensorStatus = reading_.status;
  safetyInput.temperatureC = reading_.temperatureC;
  safetyInput.setpointC = setpointC_;
  safetyInput.maxTemperatureC = settings_.maxTemperatureC;
  safetyInput.outputPct = outputPct_;
  safetyInput.mode = mode_;
  safetyInput.nowMs = nowMs;

  // Safety verdict. Kinds and recovery (detector: lib/core/src/safety.cpp,
  // thresholds: lib/core/include/core/constants.h):
  //   Runaway             latched until reboot.
  //   Overtemp            latches at max, clears 5 C below it.
  //   Sensor short/open/  recomputed every cycle from the current batch;
  //   range               they clear when readings are valid again, and a
  //                      failing sensor can swap kinds directly (no None
  //                      in between) - the log then names the new kind only.
  //   PwmFailure          synthesized below when the LEDC channel is dead;
  //                      latched until reboot (no re-attach path).
  const core::FaultReason previous = fault_;
  fault_ = safety_.evaluate(safetyInput);
  pwmReady_ = heater_.ready();
  if (!pwmReady_ && fault_ == core::FaultReason::None) {
    fault_ = core::FaultReason::PwmFailure;
  }
  if (fault_ != previous) {
    if (fault_ == core::FaultReason::None) {
      gLogger.info("fault cleared: %s", core::faultName(previous));
    } else {
      gLogger.warn("fault: %s", core::faultName(fault_));
    }
  }

  if (fault_ != core::FaultReason::None) {
    // Every kind gets the same response: cut the output, hold Fault. The
    // switch keeps the set explicit, so a new FaultReason fails to compile
    // here instead of passing through silently.
    switch (fault_) {
      case core::FaultReason::Runaway:
      case core::FaultReason::Overtemp:
      case core::FaultReason::PwmFailure:
      case core::FaultReason::SensorShort:
      case core::FaultReason::SensorOpen:
      case core::FaultReason::SensorRange:
        stopHeater();
        phase_ = core::Phase::Fault;
        break;
      case core::FaultReason::None:
        break;  // Unreachable: the arm guard excludes None.
    }
  } else if (mode_ == core::Mode::Off) {
    stopHeater();
    phase_ = core::Phase::Off;
  } else if (mode_ == core::Mode::Pid) {
    // compute() owns the automatic side: it seeds the live point, flips
    // (same-mode flips are no-ops) and runs Compute().
    outputPct_ = pid_.compute(setpointC_, reading_.temperatureC);
    outputPct_ = core::clampf(std::isfinite(outputPct_) ? outputPct_ : 0.0f,
                              0.0f, settings_.outputLimitPct);
    heater_.setDutyPercent(outputPct_);
    updatePhase(reading_.temperatureC, outputPct_);
  } else {
    // Manual owns the flip-off; nothing computes in manual, so no reset.
    pid_.setAutomatic(false);
    outputPct_ = core::clampf(manualDutyPct_, 0.0f, 100.0f);
    heater_.setDutyPercent(outputPct_);
    updatePhase(reading_.temperatureC, outputPct_);
  }

  dutyCount_ = static_cast<float>(heater_.dutyCount());
  heaterOn_ = heater_.dutyCount() > 0;
  ++stateSeq_;

  pushTelemetry(nowMs);

  ++hzCount_;
  if (nowMs - hzWindowMs_ >= 1000) {
    loopHz_ = static_cast<uint32_t>(
        static_cast<uint64_t>(hzCount_) * 1000ull / (nowMs - hzWindowMs_));
    hzCount_ = 0;
    hzWindowMs_ = nowMs;
  }
}

void HeaterController::stopHeater() {
  heater_.off();
  outputPct_ = 0.0f;
  pid_.reset();
  pid_.setAutomatic(false);
}

void HeaterController::updatePhase(float temperatureC, float outputPct) {
  if (std::fabs(temperatureC - setpointC_) <= 1.0f) {
    phase_ = core::Phase::AtSetpoint;
  } else if (temperatureC < setpointC_) {
    phase_ = core::Phase::Heating;
  } else if (outputPct <= 0.01f) {
    phase_ = core::Phase::Cooling;
  } else {
    phase_ = core::Phase::Heating;
  }
}

void HeaterController::pushTelemetry(uint32_t nowMs) {
  if (haveTelemetry_ && nowMs - lastTelemetryMs_ < core::kTelemetryPeriodMs) {
    return;
  }
  lastTelemetryMs_ = nowMs;
  haveTelemetry_ = true;

  core::Sample sample;
  sample.tMs = nowMs;
  sample.temperatureC = reading_.temperatureC;
  sample.setpointC = setpointC_;
  sample.outputPct = outputPct_;
  sample.duty = static_cast<float>(heater_.dutyCount());

  portENTER_CRITICAL(&telemetryMux_);
  telemetry_.push(sample);
  portEXIT_CRITICAL(&telemetryMux_);
}

core::State HeaterController::state(uint32_t nowMs) {
  core::State state;
  state.seq = stateSeq_;
  state.uptimeMs = nowMs;
  state.mode = mode_;
  state.phase = phase_;
  state.fault = fault_;
  state.setpointC = setpointC_;
  state.temperatureC = reading_.temperatureC;
  state.temperatureRawC = reading_.rawTemperatureC;
  state.outputPct = outputPct_;
  state.duty = dutyCount_;
  state.heaterOn = heaterOn_;
  state.pwmReady = pwmReady_;
  state.maxTemperatureC = settings_.maxTemperatureC;
  state.gains = settings_.gains;
  state.terms = pid_.terms();
  state.sensor = reading_;
  state.loopHz = loopHz_;
  return state;
}

size_t HeaterController::copyTelemetrySince(uint32_t sinceMs, core::Sample *out,
                                            size_t max) const {
  portENTER_CRITICAL(&telemetryMux_);
  // `since == 0` is the initial-history request: return the newest samples
  // rather than the oldest window in the ring.
  const size_t count =
      sinceMs == 0 ? telemetry_.copyRecent(out, max) : telemetry_.copySince(sinceMs, out, max);
  portEXIT_CRITICAL(&telemetryMux_);
  return count;
}

size_t HeaterController::copyTelemetryRecent(core::Sample *out, size_t max) const {
  portENTER_CRITICAL(&telemetryMux_);
  const size_t count = telemetry_.copyRecent(out, max);
  portEXIT_CRITICAL(&telemetryMux_);
  return count;
}

void HeaterController::clearTelemetry() {
  portENTER_CRITICAL(&telemetryMux_);
  telemetry_.clear();
  portEXIT_CRITICAL(&telemetryMux_);
}
