#include <unity.h>

#include <cmath>

#include "core/thermistor.h"

void setUp() {}
void tearDown() {}

namespace {

core::AdcSample sampleAt(float mv, uint16_t raw) {
  core::AdcSample sample;
  sample.millivolts = mv;
  sample.raw = raw;
  return sample;
}

}  // namespace

static void test_thermistor_conversion_beta_points() {
  core::Thermistor thermistor;

  // 100 C: R ~= 6.98k, node ~= 1.971 V
  core::SensorReading r100 = thermistor.convert(1971.0f, 2446);
  TEST_ASSERT_TRUE(r100.valid);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 100.0f, r100.temperatureC);

  // 150 C: R ~= 2.00k, node ~= 0.985 V
  core::SensorReading r150 = thermistor.convert(985.0f, 1222);
  TEST_ASSERT_TRUE(r150.valid);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, r150.temperatureC);

  // 250 C: R ~= 335 ohm, node ~= 0.220 V
  core::SensorReading r250 = thermistor.convert(220.0f, 273);
  TEST_ASSERT_TRUE(r250.valid);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 250.0f, r250.temperatureC);
}

static void test_thermistor_railed_cold_reading_is_below_range() {
  core::Thermistor thermistor;
  core::SensorReading reading = thermistor.convert(3150.0f, 4095);
  TEST_ASSERT_TRUE(reading.valid);
  TEST_ASSERT_EQUAL(static_cast<int>(core::SensorStatus::BelowRange),
                    static_cast<int>(reading.status));
  TEST_ASSERT_FLOAT_WITHIN(1.5f, 32.3f, reading.temperatureC);
}

static void test_thermistor_hard_wiring_faults() {
  core::Thermistor thermistor;
  TEST_ASSERT_EQUAL(static_cast<int>(core::SensorStatus::Short),
                    static_cast<int>(thermistor.convert(0.0f, 0).status));
  TEST_ASSERT_EQUAL(static_cast<int>(core::SensorStatus::Open),
                    static_cast<int>(thermistor.convert(3290.0f, 4095).status));
}

static void test_thermistor_batch_filter_and_offset() {
  core::Thermistor thermistor;
  core::AdcSample samples[5];
  for (size_t i = 0; i < 5; ++i) samples[i] = sampleAt(985.0f, 1222);

  core::SensorReading first = thermistor.process(samples, 5);
  TEST_ASSERT_TRUE(first.valid);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, first.temperatureC);

  core::NtcConfig config = thermistor.config();
  config.offsetC = 1.5f;
  thermistor.setConfig(config);
  core::SensorReading offset = thermistor.process(samples, 5);
  TEST_ASSERT_TRUE(offset.valid);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 151.5f, offset.temperatureC);
}

static void test_thermistor_ema_step_and_raw_median() {
  core::Thermistor thermistor;
  core::AdcSample hot[5];
  for (size_t i = 0; i < 5; ++i) hot[i] = sampleAt(985.0f, 1222);  // ~150 C
  core::SensorReading first = thermistor.process(hot, 5);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, first.temperatureC);

  // A step down to ~140 C: the EMA (alpha 0.25) moves a quarter of the
  // way, so the smoothed temperature lags the live measurement.
  core::AdcSample step[5];
  for (size_t i = 0; i < 5; ++i) step[i] = sampleAt(1147.0f, 1423);  // ~140 C
  core::SensorReading smoothed = thermistor.process(step, 5);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 147.5f, smoothed.temperatureC);

  // temperatureRaw is the live batch median, not the smoothed value.
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 140.0f, smoothed.rawTemperatureC);

  // setConfig reseeds the EMA: the next batch reads raw again.
  core::NtcConfig config = thermistor.config();
  thermistor.setConfig(config);
  core::SensorReading reseeded = thermistor.process(step, 5);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 140.0f, reseeded.temperatureC);
}

static void test_thermistor_outlier_rejection() {
  core::Thermistor thermistor;
  core::AdcSample samples[5];
  for (size_t i = 0; i < 4; ++i) samples[i] = sampleAt(985.0f, 1222);
  samples[4] = sampleAt(0.0f, 0);
  core::SensorReading reading = thermistor.process(samples, 5);
  TEST_ASSERT_TRUE(reading.valid);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, reading.temperatureC);

  core::Thermistor failed;
  core::AdcSample bad[5];
  for (size_t i = 0; i < 3; ++i) bad[i] = sampleAt(0.0f, 0);
  bad[3] = sampleAt(985.0f, 1222);
  bad[4] = sampleAt(985.0f, 1222);
  core::SensorReading fault = failed.process(bad, 5);
  TEST_ASSERT_FALSE(fault.valid);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_thermistor_conversion_beta_points);
  RUN_TEST(test_thermistor_railed_cold_reading_is_below_range);
  RUN_TEST(test_thermistor_hard_wiring_faults);
  RUN_TEST(test_thermistor_batch_filter_and_offset);
  RUN_TEST(test_thermistor_ema_step_and_raw_median);
  RUN_TEST(test_thermistor_outlier_rejection);
  return UNITY_END();
}
