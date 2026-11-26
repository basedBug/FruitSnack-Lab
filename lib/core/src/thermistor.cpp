#include "core/thermistor.h"

#include <cmath>

namespace core {
namespace {

constexpr size_t kMaxSamples = 8;
constexpr float kKelvinOffset = 273.15f;

float clampf(float value, float low, float high) {
  return value < low ? low : (value > high ? high : value);
}

float median(float *values, size_t count) {
  for (size_t i = 1; i < count; ++i) {
    const float value = values[i];
    size_t j = i;
    while (j > 0 && values[j - 1] > value) {
      values[j] = values[j - 1];
      --j;
    }
    values[j] = value;
  }
  return values[count / 2];
}

SensorStatus sensorFaultFromStatus(SensorStatus status) {
  switch (status) {
    case SensorStatus::Short: return SensorStatus::Short;
    case SensorStatus::Open: return SensorStatus::Open;
    case SensorStatus::Range: return SensorStatus::Range;
    default: return SensorStatus::Range;
  }
}

}  // namespace

void Thermistor::setConfig(const NtcConfig &config) {
  config_ = config;
  reset();
}

void Thermistor::reset() {
  haveEma_ = false;
  emaC_ = 0.0f;
}

SensorReading Thermistor::convert(float millivolts, uint16_t raw) const {
  SensorReading reading;
  reading.adcMillivolts = millivolts;
  reading.adcRaw = raw;

  const float vref = config_.adcReferenceV > 0.0f ? config_.adcReferenceV : kDefaultAdcReferenceV;
  const float pullup = config_.pullupOhms > 0.0f ? config_.pullupOhms : kDefaultNtcPullupOhms;
  const float beta = config_.beta > 0.0f ? config_.beta : kDefaultNtcBeta;
  const float nominal = config_.nominalResistanceOhms > 0.0f ? config_.nominalResistanceOhms
                                                             : kDefaultNtcNominalOhms;
  const float nominalK = config_.nominalTempC + kKelvinOffset;

  if (!std::isfinite(millivolts)) {
    reading.status = SensorStatus::Range;
    return reading;
  }

  float vnode = millivolts / 1000.0f;
  if (vnode <= 0.005f * vref) {
    reading.status = SensorStatus::Short;
    return reading;
  }
  if (vnode >= 0.995f * vref) {
    reading.status = SensorStatus::Open;
    return reading;
  }

  const bool railed = raw >= kAdcRailRaw;
  if (railed || vnode * 1000.0f > kAdcSaturationMv) {
    vnode = kAdcSaturationMv / 1000.0f;
  }

  const float fraction = clampf(vnode / vref, 1.0e-5f, 0.99999f);
  const float resistance = pullup * fraction / (1.0f - fraction);
  if (!(resistance > 0.0f) || !std::isfinite(resistance)) {
    reading.status = SensorStatus::Range;
    return reading;
  }
  reading.resistanceOhms = resistance;

  const float inverseK = 1.0f / nominalK + (1.0f / beta) * std::log(resistance / nominal);
  if (!std::isfinite(inverseK) || inverseK <= 0.0f) {
    reading.status = SensorStatus::Range;
    return reading;
  }

  const float celsius = 1.0f / inverseK - kKelvinOffset;
  if (!std::isfinite(celsius) || celsius < kSensorMinValidC || celsius > kSensorMaxValidC) {
    reading.status = SensorStatus::Range;
    return reading;
  }

  reading.valid = true;
  reading.temperatureC = celsius;
  reading.rawTemperatureC = celsius;
  reading.status = (railed || vnode * 1000.0f > kAdcMaxValidMv) ? SensorStatus::BelowRange
                                                                 : SensorStatus::Ok;
  return reading;
}

SensorReading Thermistor::process(const AdcSample *samples, size_t count) {
  SensorReading result;
  if (samples == nullptr || count == 0) {
    result.status = SensorStatus::Range;
    return result;
  }
  if (count > kMaxSamples) count = kMaxSamples;

  SensorReading valid[kMaxSamples];
  float temperatures[kMaxSamples];
  float millivolts[kMaxSamples];
  float rawCodes[kMaxSamples];
  float resistances[kMaxSamples];
  size_t validCount = 0;
  SensorStatus worstInvalid = SensorStatus::Range;
  bool anyBelowRange = false;

  for (size_t i = 0; i < count; ++i) {
    const SensorReading reading = convert(samples[i].millivolts, samples[i].raw);
    if (reading.valid) {
      valid[validCount] = reading;
      temperatures[validCount] = reading.temperatureC;
      millivolts[validCount] = reading.adcMillivolts;
      rawCodes[validCount] = static_cast<float>(reading.adcRaw);
      resistances[validCount] = reading.resistanceOhms;
      if (reading.status == SensorStatus::BelowRange) anyBelowRange = true;
      ++validCount;
    } else {
      worstInvalid = sensorFaultFromStatus(reading.status);
    }
  }

  const size_t needed = count / 2 + 1;
  if (validCount < needed) {
    result.status = worstInvalid;
    result.valid = false;
    return result;
  }

  const float rawTemperature = median(temperatures, validCount);
  const float adcMv = median(millivolts, validCount);
  const float adcRaw = median(rawCodes, validCount);
  const float resistance = median(resistances, validCount);

  if (!haveEma_) {
    emaC_ = rawTemperature;
    haveEma_ = true;
  } else {
    emaC_ += kThermistorEmaAlpha * (rawTemperature - emaC_);
  }

  result.status = anyBelowRange ? SensorStatus::BelowRange : SensorStatus::Ok;
  result.valid = true;
  result.temperatureC = emaC_ + config_.offsetC;
  result.rawTemperatureC = rawTemperature;
  result.adcMillivolts = adcMv;
  result.adcRaw = static_cast<uint16_t>(adcRaw + 0.5f);
  result.resistanceOhms = resistance;
  return result;
}

}  // namespace core
