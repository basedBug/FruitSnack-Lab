#include "control/pid_controller.h"

#include <cmath>

PidController::PidController()
    : pid_(&input_, &output_, &setpoint_, 0.0f, 0.0f, 0.0f,
           QuickPID::pMode::pOnError, QuickPID::dMode::dOnMeas,
           QuickPID::iAwMode::iAwCondition, QuickPID::Action::direct) {
  pid_.SetOutputLimits(0.0f, 100.0f);
  // The compute gate below equals the control-task period (50 ms). Task
  // wakes are tick-quantized, so a wake can occasionally land just under
  // the gate and Compute() skips that cycle: the output holds, the
  // integrator misses one step and dTerm spans 100 ms once. Known-benign;
  // only execution variance can push a wake below the gate.
  pid_.SetSampleTimeUs(50000);
  pid_.SetMode(QuickPID::Control::manual);
}

void PidController::configure(const core::PidGains &gains) {
  pid_.SetTunings(gains.kp, gains.ki, gains.kd, QuickPID::pMode::pOnError,
                  QuickPID::dMode::dOnMeas, QuickPID::iAwMode::iAwCondition);
  // QuickPID wipes the accumulated integrator when Ki == 0, and a bumpless
  // transition seed would otherwise freeze as a permanent output bias with
  // nothing left to adjust it. A zero ki therefore starts fresh.
  if (gains.ki == 0.0f) reset();
}

void PidController::setOutputLimit(float percent) {
  if (!std::isfinite(percent)) percent = 100.0f;
  if (percent < 0.0f) percent = 0.0f;
  if (percent > 100.0f) percent = 100.0f;
  outputLimit_ = percent;
  // QuickPID silently ignores a degenerate range (Min >= Max), so a zero
  // limit must not be forwarded: the library would keep clamping at its
  // previous range while outputLimit_ says zero. compute() pins the drive
  // to outputLimit_ itself, and the library's anti-windup keeps operating
  // at the last valid range until a non-zero limit arrives.
  if (outputLimit_ > 0.0f) pid_.SetOutputLimits(0.0f, outputLimit_);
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
  // Seed first, then flip: the manual→automatic transition copies the live
  // values into the PID state, so a (re)entry starts from the current process
  // point instead of reset-era zeros, and dOnMeas sees a clean first cycle.
  // Same-mode flips are no-ops in QuickPID, so flipping every cycle is free.
  setpoint_ = setpointC;
  input_ = measurementC;
  setAutomatic(true);
  pid_.Compute();
  // The final clamp belongs to this controller, not the library: it stays
  // correct even when outputLimit_ is zero and QuickPID is still clamping
  // at its last accepted range.
  if (output_ > outputLimit_) output_ = outputLimit_;
  if (output_ < 0.0f) output_ = 0.0f;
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
