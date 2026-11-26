#include "control/pid_controller.h"

#include <cmath>

PidController::PidController()
    : pid_(&input_, &output_, &setpoint_, 0.0f, 0.0f, 0.0f,
           QuickPID::pMode::pOnError, QuickPID::dMode::dOnMeas,
           QuickPID::iAwMode::iAwCondition, QuickPID::Action::direct) {
  pid_.SetOutputLimits(0.0f, 100.0f);
  pid_.SetSampleTimeUs(50000);
  pid_.SetMode(QuickPID::Control::manual);
}

void PidController::configure(const core::PidGains &gains) {
  pid_.SetTunings(gains.kp, gains.ki, gains.kd, QuickPID::pMode::pOnError,
                  QuickPID::dMode::dOnMeas, QuickPID::iAwMode::iAwCondition);
}

void PidController::setOutputLimit(float percent) {
  if (!std::isfinite(percent)) percent = 100.0f;
  if (percent < 0.0f) percent = 0.0f;
  if (percent > 100.0f) percent = 100.0f;
  outputLimit_ = percent;
  pid_.SetOutputLimits(0.0f, outputLimit_);
}

void PidController::setSampleTimeMs(uint32_t periodMs) {
  if (periodMs > 0) pid_.SetSampleTimeUs(periodMs * 1000);
}

void PidController::setAutomatic(bool automatic) {
  pid_.SetMode(automatic ? QuickPID::Control::automatic : QuickPID::Control::manual);
}

void PidController::reset() {
  pid_.Reset();
  output_ = 0.0f;
  input_ = 0.0f;
  setpoint_ = 0.0f;
}

float PidController::compute(float setpointC, float measurementC) {
  if (!std::isfinite(setpointC) || !std::isfinite(measurementC)) return output_;
  setpoint_ = setpointC;
  input_ = measurementC;
  pid_.Compute();
  return output_;
}

core::PidTerms PidController::terms() {
  core::PidTerms terms;
  terms.p = pid_.GetPterm();
  terms.i = pid_.GetIterm();
  terms.d = pid_.GetDterm();
  terms.saturated =
      (output_ >= outputLimit_ - 0.01f && setpoint_ > input_) ||
      (output_ <= 0.01f && setpoint_ < input_);
  return terms;
}
