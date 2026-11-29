// FruitSnack core constants.
//
// These values are hardware-independent and safe to use from native tests.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace core {

// Sensor limits. The NTC beta model is not trusted outside this range.
constexpr float kSensorMinValidC = -20.0f;
constexpr float kSensorMaxValidC = 350.0f;
constexpr float kDefaultMaxTemperatureC = 250.0f;
constexpr float kMinSetpointC = 0.0f;

// Timing.
constexpr uint32_t kControlPeriodMs = 50;
constexpr uint32_t kTelemetryPeriodMs = 100;
constexpr size_t kTelemetryCapacity = 1200;  // 120 s at 10 Hz

// Thermal-runaway supervision.
constexpr uint32_t kRunawayPidWindowMs = 60000;
constexpr float kRunawayPidMinOutputPct = 20.0f;
constexpr float kRunawayPidMinErrorC = 5.0f;
constexpr float kRunawayPidMinRiseC = 2.0f;

constexpr uint32_t kRunawayManualWindowMs = 300000;
constexpr float kRunawayManualMinOutputPct = 50.0f;
constexpr float kRunawayManualMaxTempC = 100.0f;
constexpr float kRunawayManualMinRiseC = 5.0f;

// Overtemp latch clears only after the temperature falls this far below the
// configured limit.
constexpr float kOvertempClearMarginC = 5.0f;

// Defaults.
constexpr float kDefaultOutputLimitPct = 100.0f;
constexpr float kDefaultSensorOffsetC = 0.0f;
constexpr float kDefaultNtcPullupOhms = 4700.0f;
constexpr float kDefaultNtcNominalOhms = 100000.0f;
constexpr float kDefaultNtcNominalC = 25.0f;
constexpr float kDefaultNtcBeta = 3950.0f;
constexpr float kDefaultAdcReferenceV = 3.3f;
constexpr float kDefaultAdcMax = 4095.0f;

// NTC acquisition.
constexpr size_t kThermistorSamplesPerCycle = 5;
constexpr int kAdcRailRaw = 4090;
constexpr float kAdcMaxValidMv = 2900.0f;
constexpr float kAdcSaturationMv = 3100.0f;
constexpr float kThermistorEmaAlpha = 0.25f;

constexpr size_t kMaxHostnameLen = 31;

}  // namespace core
