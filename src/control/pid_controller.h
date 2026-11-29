#pragma once

#include <QuickPID.h>

#include "core/types.h"

class PidController {
 public:
  PidController();

  void configure(const core::PidGains &gains);
  void setOutputLimit(float percent);
  void setSampleTimeMs(uint32_t periodMs);
  void setAutomatic(bool automatic);
  void reset();

  float compute(float setpointC, float measurementC);
  core::PidTerms terms();

 private:
  float input_ = 0.0f;
  float output_ = 0.0f;
  float setpoint_ = 0.0f;
  float outputLimit_ = 100.0f;
  QuickPID pid_;
};
