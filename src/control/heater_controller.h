// Single-owner control core. The control task calls update() at 20 Hz and
// handle() for queued commands; the rest of the firmware only reads snapshots.
#pragma once

#include <Arduino.h>
#include <stdint.h>

#include "core/safety.h"
#include "core/settings.h"
#include "core/telemetry.h"
#include "core/thermistor.h"
#include "core/types.h"
#include "platform/adc_sensor.h"
#include "platform/heater_pwm.h"
#include "control/pid_controller.h"

struct Command {
  enum class Type : uint8_t {
    SetMode,
    SetSetpoint,
    SetManualDuty,
    SetGains,
    ApplySettings,
    ClearTelemetry,
  };

  Type type = Type::SetMode;
  core::Mode mode = core::Mode::Off;
  float value = 0.0f;
  core::PidGains gains{};
  core::Settings settings{};
};

class HeaterController {
 public:
  void begin(const core::Settings &settings, uint8_t ntcPin, uint8_t heaterPin,
             uint32_t pwmFrequencyHz, uint8_t pwmBits);
  void handle(const Command &command);
  void update(uint32_t nowMs);

  core::State state(uint32_t nowMs);
  size_t copyTelemetrySince(uint32_t sinceMs, core::Sample *out, size_t max) const;
  size_t copyTelemetryRecent(core::Sample *out, size_t max) const;
  void clearTelemetry();

  core::Mode mode() const { return mode_; }
  core::FaultReason fault() const { return fault_; }
  core::Settings settings() const { return settings_; }

 private:
  void applySettings(const core::Settings &settings);
  void stopHeater();
  void pushTelemetry(uint32_t nowMs);
  void updatePhase(float temperatureC, float outputPct);

  AdcSensor adc_;
  HeaterPwm heater_;
  core::Thermistor thermistor_;
  PidController pid_;
  core::Safety safety_;
  core::TelemetryRing telemetry_;

  core::Settings settings_{};
  core::Mode mode_ = core::Mode::Off;
  core::Phase phase_ = core::Phase::Off;
  core::FaultReason fault_ = core::FaultReason::None;
  core::SensorReading reading_{};

  float setpointC_ = 0.0f;
  float manualDutyPct_ = 0.0f;
  float outputPct_ = 0.0f;
  float dutyCount_ = 0.0f;
  bool heaterOn_ = false;
  bool pwmReady_ = false;

  uint32_t stateSeq_ = 0;
  uint32_t lastTelemetryMs_ = 0;
  bool haveTelemetry_ = false;
  uint32_t hzWindowMs_ = 0;
  uint32_t hzCount_ = 0;
  uint32_t loopHz_ = 0;

  mutable portMUX_TYPE telemetryMux_ = portMUX_INITIALIZER_UNLOCKED;
};
