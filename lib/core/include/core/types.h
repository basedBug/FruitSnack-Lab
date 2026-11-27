// Shared POD contracts for the control core, web API, console and UI.
#pragma once

#include <stdint.h>
#include <cstring>

#include "core/constants.h"

namespace core {

enum class Mode : uint8_t { Off = 0, Pid = 1, Manual = 2 };

enum class Phase : uint8_t {
  Off = 0,
  Heating = 1,
  AtSetpoint = 2,
  Cooling = 3,
  Fault = 4,
};

enum class FaultReason : uint8_t {
  None = 0,
  SensorShort = 1,
  SensorOpen = 2,
  SensorRange = 3,
  Overtemp = 4,
  Runaway = 5,
  PwmFailure = 6,
};

enum class SensorStatus : uint8_t {
  Ok = 0,
  BelowRange = 1,
  Short = 2,
  Open = 3,
  Range = 4,
};

enum class WifiState : uint8_t {
  Ap = 0,
  Connecting = 1,
  Connected = 2,
  Disconnected = 3,
};

/// Tuning parameters set by the user (console `pid` or the dashboard gains).
struct PidGains {
  float kp = 0.0f;
  float ki = 0.0f;
  float kd = 0.0f;
};

/// Instantaneous contributions computed each control cycle. Read-only
/// telemetry, reported next to the gains so tuning sessions can see the split.
struct PidTerms {
  float p = 0.0f;
  float i = 0.0f;
  float d = 0.0f;
  bool saturated = false;
};

struct Settings {
  uint32_t version = 1;
  char hostname[32] = "fruitsnack";
  char wifiSsid[33] = {0};
  char wifiPassword[65] = {0};
  float setpointC = 0.0f;
  float maxTemperatureC = kDefaultMaxTemperatureC;
  float outputLimitPct = kDefaultOutputLimitPct;
  float sensorOffsetC = kDefaultSensorOffsetC;
  float ntcPullupOhms = kDefaultNtcPullupOhms;
  PidGains gains{};
};

struct SensorReading {
  SensorStatus status = SensorStatus::Ok;
  bool valid = false;
  float temperatureC = 0.0f;     // filtered, includes calibration offset
  float rawTemperatureC = 0.0f;  // median of the latest batch, no offset
  float adcMillivolts = 0.0f;
  uint16_t adcRaw = 0;
  float resistanceOhms = 0.0f;
};

/// Application-layer diagnostics, reported in the `system` group of
/// `GET /api/state`. Filled by the app layer; the control core never
/// touches these.
struct Diagnostics {
  uint32_t freeHeap = 0;
  uint32_t minFreeHeap = 0;
  uint8_t heapFragmentation = 0;
  int32_t wifiRssi = 0;
  WifiState wifiState = WifiState::Disconnected;
  char ipAddress[16] = {0};
  char hostname[32] = {0};
};

struct State {
  uint32_t seq = 0;
  uint32_t uptimeMs = 0;
  Mode mode = Mode::Off;
  Phase phase = Phase::Off;
  FaultReason fault = FaultReason::None;
  float setpointC = 0.0f;
  float temperatureC = 0.0f;
  float temperatureRawC = 0.0f;
  float outputPct = 0.0f;
  /// Raw LEDC count (0-255). Exposed on the UART telemetry frames only;
  /// the REST API reports the drive level as `output` percent.
  float duty = 0.0f;
  bool heaterOn = false;
  bool pwmReady = false;
  float maxTemperatureC = kDefaultMaxTemperatureC;
  PidGains gains{};
  PidTerms terms{};
  SensorReading sensor{};
  uint32_t loopHz = 0;
  Diagnostics diagnostics{};
};

struct Sample {
  uint32_t tMs = 0;
  float temperatureC = 0.0f;
  float setpointC = 0.0f;
  float outputPct = 0.0f;
  /// Raw LEDC count, kept for the UART telemetry frames only.
  float duty = 0.0f;
};

inline const char *modeName(Mode mode) {
  switch (mode) {
    case Mode::Off: return "off";
    case Mode::Pid: return "pid";
    case Mode::Manual: return "manual";
  }
  return "unknown";
}

inline const char *phaseName(Phase phase) {
  switch (phase) {
    case Phase::Off: return "off";
    case Phase::Heating: return "heating";
    case Phase::AtSetpoint: return "at-setpoint";
    case Phase::Cooling: return "cooling";
    case Phase::Fault: return "fault";
  }
  return "unknown";
}

inline const char *faultName(FaultReason fault) {
  switch (fault) {
    case FaultReason::None: return "none";
    case FaultReason::SensorShort: return "sensor-short";
    case FaultReason::SensorOpen: return "sensor-open";
    case FaultReason::SensorRange: return "sensor-range";
    case FaultReason::Overtemp: return "overtemp";
    case FaultReason::Runaway: return "runaway";
    case FaultReason::PwmFailure: return "pwm-failure";
  }
  return "unknown";
}

inline const char *sensorStatusName(SensorStatus status) {
  switch (status) {
    case SensorStatus::Ok: return "ok";
    case SensorStatus::BelowRange: return "below-range";
    case SensorStatus::Short: return "short";
    case SensorStatus::Open: return "open";
    case SensorStatus::Range: return "range";
  }
  return "unknown";
}

inline const char *wifiStateName(WifiState state) {
  switch (state) {
    case WifiState::Ap: return "ap";
    case WifiState::Connecting: return "connecting";
    case WifiState::Connected: return "connected";
    case WifiState::Disconnected: return "disconnected";
  }
  return "unknown";
}

inline bool modeFromName(const char *text, Mode &out) {
  if (text == nullptr) return false;
  if (strcmp(text, "off") == 0) {
    out = Mode::Off;
    return true;
  }
  if (strcmp(text, "pid") == 0) {
    out = Mode::Pid;
    return true;
  }
  if (strcmp(text, "manual") == 0) {
    out = Mode::Manual;
    return true;
  }
  return false;
}

}  // namespace core
