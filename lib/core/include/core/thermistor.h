// NTC100K beta-model conversion and median/EMA filtering.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/types.h"

namespace core {

struct AdcSample {
  float millivolts = 0.0f;
  uint16_t raw = 0;
};

struct NtcConfig {
  float nominalResistanceOhms = kDefaultNtcNominalOhms;
  float nominalTempC = kDefaultNtcNominalC;
  float beta = kDefaultNtcBeta;
  float pullupOhms = kDefaultNtcPullupOhms;
  float adcReferenceV = kDefaultAdcReferenceV;
  float adcMax = kDefaultAdcMax;
  float offsetC = kDefaultSensorOffsetC;
};

class Thermistor {
 public:
  Thermistor() = default;
  explicit Thermistor(const NtcConfig &config) : config_(config) {}

  void setConfig(const NtcConfig &config);
  const NtcConfig &config() const { return config_; }

  /// Convert one raw ADC sample without filtering.
  SensorReading convert(float millivolts, uint16_t raw) const;

  /// Convert a batch, reject outliers, apply the median and EMA, and apply
  /// the calibration offset to the filtered value.
  SensorReading process(const AdcSample *samples, size_t count);

  void reset();

 private:
  NtcConfig config_{};
  bool haveEma_ = false;
  float emaC_ = 0.0f;
};

}  // namespace core
