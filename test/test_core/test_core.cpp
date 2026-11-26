#include <unity.h>

#include <cmath>
#include <cstring>

#include "core/safety.h"
#include "core/settings.h"
#include "core/status_pattern.h"
#include "core/telemetry.h"
#include "core/thermistor.h"
#include "core/uart_frames.h"

void setUp() {}
void tearDown() {}

namespace {

core::AdcSample sampleAt(float mv, uint16_t raw) {
  core::AdcSample sample;
  sample.millivolts = mv;
  sample.raw = raw;
  return sample;
}

core::SafetyInput safetyInput(float temperature, float setpoint, float output,
                              core::Mode mode, uint32_t now) {
  core::SafetyInput input;
  input.sensorValid = true;
  input.sensorStatus = core::SensorStatus::Ok;
  input.temperatureC = temperature;
  input.setpointC = setpoint;
  input.maxTemperatureC = 250.0f;
  input.outputPct = output;
  input.mode = mode;
  input.nowMs = now;
  return input;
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

static void test_safety_overtemp_latch_and_hysteresis() {
  core::Safety safety;
  core::SafetyInput input = safetyInput(260.0f, 200.0f, 0.0f, core::Mode::Pid, 0);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Overtemp),
                    static_cast<int>(safety.evaluate(input)));

  input.temperatureC = 246.0f;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Overtemp),
                    static_cast<int>(safety.evaluate(input)));

  input.temperatureC = 240.0f;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(input)));
}

static void test_safety_sensor_fault_wins() {
  core::Safety safety;
  core::SafetyInput input = safetyInput(30.0f, 200.0f, 100.0f, core::Mode::Pid, 0);
  input.sensorValid = false;
  input.sensorStatus = core::SensorStatus::Short;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::SensorShort),
                    static_cast<int>(safety.evaluate(input)));
}

static void test_safety_runaway_when_temperature_does_not_rise() {
  core::Safety safety;
  core::SafetyInput input = safetyInput(32.0f, 200.0f, 100.0f, core::Mode::Pid, 0);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(input)));

  input.nowMs = core::kRunawayPidWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Runaway),
                    static_cast<int>(safety.evaluate(input)));

  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Runaway),
                    static_cast<int>(safety.evaluate(input)));
}

static void test_safety_no_runaway_when_temperature_rises() {
  core::Safety safety;
  core::SafetyInput input = safetyInput(32.0f, 200.0f, 100.0f, core::Mode::Pid, 0);
  safety.evaluate(input);

  input.temperatureC = 40.0f;
  input.nowMs = core::kRunawayPidWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(input)));
}

static void test_safety_manual_runaway() {
  core::Safety safety;
  core::SafetyInput input = safetyInput(32.0f, 0.0f, 100.0f, core::Mode::Manual, 0);
  safety.evaluate(input);

  input.nowMs = core::kRunawayManualWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Runaway),
                    static_cast<int>(safety.evaluate(input)));
}

static void test_safety_reset_clears_latches() {
  core::Safety safety;
  core::SafetyInput input = safetyInput(32.0f, 200.0f, 100.0f, core::Mode::Pid, 0);
  safety.evaluate(input);
  input.nowMs = core::kRunawayPidWindowMs;
  safety.evaluate(input);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Runaway),
                    static_cast<int>(safety.active()));
  safety.reset();
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.active()));
}

static void test_telemetry_ring_wrap_and_copy() {
  core::TelemetryRing ring;
  for (uint32_t i = 0; i < 3; ++i) {
    core::Sample sample;
    sample.tMs = i;
    ring.push(sample);
  }
  TEST_ASSERT_EQUAL_UINT32(3, ring.size());

  core::Sample out[4];
  TEST_ASSERT_EQUAL_UINT32(3, ring.copySince(0, out, 4));
  TEST_ASSERT_EQUAL_UINT32(0, out[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(2, out[2].tMs);

  TEST_ASSERT_EQUAL_UINT32(2, ring.copyRecent(out, 2));
  TEST_ASSERT_EQUAL_UINT32(1, out[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(2, out[1].tMs);

  for (uint32_t i = 3; i < core::kTelemetryCapacity + 5; ++i) {
    core::Sample sample;
    sample.tMs = i;
    ring.push(sample);
  }
  TEST_ASSERT_EQUAL_UINT32(core::kTelemetryCapacity, ring.size());
  TEST_ASSERT_EQUAL_UINT32(1, ring.copyRecent(out, 1));
  TEST_ASSERT_EQUAL_UINT32(core::kTelemetryCapacity + 4, out[0].tMs);
}

static void test_uart_ascii_frame_is_byte_exact() {
  char out[80];
  const size_t length = core::formatAsciiTelemetry(out, sizeof(out), 1234, 100.0f,
                                                   150.0f, 42.0f);
  TEST_ASSERT_EQUAL_STRING("1234,100.00,150.00,42\n", out);
  TEST_ASSERT_EQUAL_UINT32(22, length);
}

static void test_uart_binary_frame_is_byte_exact() {
  uint8_t out[32];
  const size_t length = core::formatBinaryTelemetry(out, sizeof(out), 123000,
                                                    100.0f, 150.0f, 42.0f);
  TEST_ASSERT_EQUAL_UINT32(core::kBinaryTelemetrySize, length);
  TEST_ASSERT_EQUAL_UINT8(0xAA, out[0]);
  TEST_ASSERT_EQUAL_UINT8(0x55, out[1]);

  float values[4];
  std::memcpy(values, out + 2, sizeof(values));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 123.0f, values[0]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 100.0f, values[1]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 150.0f, values[2]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 42.0f, values[3]);
}

static void test_settings_sanitize() {
  core::Settings settings = core::defaultSettings();
  settings.maxTemperatureC = 500.0f;
  settings.setpointC = 999.0f;
  settings.outputLimitPct = 150.0f;
  settings.sensorOffsetC = 100.0f;
  settings.ntcPullupOhms = 0.0f;
  settings.gains.kp = -1.0f;
  std::strcpy(settings.hostname, "FRUITSNAKE");

  core::sanitizeSettings(settings);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 350.0f, settings.maxTemperatureC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 350.0f, settings.setpointC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, settings.outputLimitPct);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, settings.sensorOffsetC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 4700.0f, settings.ntcPullupOhms);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, settings.gains.kp);
  TEST_ASSERT_EQUAL_STRING("fruitsnake", settings.hostname);
}

static core::StatusInputs statusInputs(
    const core::State &state,
    core::WifiState wifi = core::WifiState::Connected,
    uint32_t nowMs = 0) {
  return core::StatusInputs{state, wifi, nowMs};
}

static void test_status_pattern_fault_precedence() {
  core::State state;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::Heating;
  state.fault = core::FaultReason::Runaway;
  state.outputPct = 100.0f;

  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  in.booting = true;
  in.activityAgeMs = 0;
  core::LedFrame frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(255, frame.r);
  TEST_ASSERT_EQUAL_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.b);

  in.nowMs = 100;
  frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_EQUAL_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.b);
}

static void test_status_pattern_overtemp_alternates() {
  core::State state;
  state.fault = core::FaultReason::Overtemp;
  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  core::LedFrame red = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(255, red.r);
  TEST_ASSERT_EQUAL_UINT8(0, red.g);

  in.nowMs = 250;
  core::LedFrame amber = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(255, amber.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, amber.g);
}

static void test_status_pattern_stale_wins() {
  core::State state;
  state.mode = core::Mode::Off;
  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  in.stale = true;
  core::LedFrame frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(255, frame.r);
  TEST_ASSERT_EQUAL_UINT8(255, frame.g);
  TEST_ASSERT_EQUAL_UINT8(255, frame.b);

  in.nowMs = 60;
  frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_EQUAL_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.b);
}

static void test_status_pattern_thermal_colors() {
  core::State state;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::AtSetpoint;
  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  core::LedFrame frame = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);

  state.phase = core::Phase::Cooling;
  frame = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.b);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
}

static void test_status_pattern_boot_white() {
  core::State state;
  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  in.booting = true;
  core::LedFrame frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(255, frame.r);
  TEST_ASSERT_EQUAL_UINT8(255, frame.g);
  TEST_ASSERT_EQUAL_UINT8(255, frame.b);

  in.booting = false;
  frame = core::statusFrame(in);
  TEST_ASSERT_FALSE(frame.r == 255 && frame.g == 255 && frame.b == 255);
}

static void test_status_pattern_activity_flash() {
  core::State state;
  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  in.activityAgeMs = 0;
  core::LedFrame frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.g);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.b);
  TEST_ASSERT_GREATER_THAN_UINT8(frame.g, frame.b);

  in.activityAgeMs = 100;
  frame = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.g);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.b);

  in.activityAgeMs = 200;
  frame = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(frame.b, frame.g);
}

static void test_status_pattern_dashboard_idle() {
  core::State state;
  core::StatusInputs in = statusInputs(state, core::WifiState::Connected, 0);
  core::LedFrame green = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, green.g);
  TEST_ASSERT_GREATER_THAN_UINT8(green.b, green.g);

  in.dashboardConnected = true;
  core::LedFrame blue = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, blue.b);
  TEST_ASSERT_GREATER_THAN_UINT8(blue.g, blue.b);
}

static void test_status_pattern_wifi_states() {
  core::State state;
  core::StatusInputs in = statusInputs(state, core::WifiState::Ap, 0);
  core::LedFrame dimPurple = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimPurple.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimPurple.b);

  in.nowMs = 1000;
  core::LedFrame brightPurple = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(dimPurple.r, brightPurple.r);
  TEST_ASSERT_GREATER_THAN_UINT8(dimPurple.b, brightPurple.b);

  in.wifi = core::WifiState::Connecting;
  in.nowMs = 0;
  core::LedFrame dimAmber = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimAmber.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimAmber.g);
  in.nowMs = 600;
  core::LedFrame brightAmber = core::statusFrame(in);
  TEST_ASSERT_GREATER_THAN_UINT8(dimAmber.r, brightAmber.r);

  in.wifi = core::WifiState::Disconnected;
  in.nowMs = 0;
  core::LedFrame lost = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(0, lost.r);
  TEST_ASSERT_EQUAL_UINT8(80, lost.g);
  TEST_ASSERT_EQUAL_UINT8(255, lost.b);

  in.nowMs = 100;
  core::LedFrame base = core::statusFrame(in);
  TEST_ASSERT_EQUAL_UINT8(0, base.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, base.g);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_thermistor_conversion_beta_points);
  RUN_TEST(test_thermistor_railed_cold_reading_is_below_range);
  RUN_TEST(test_thermistor_hard_wiring_faults);
  RUN_TEST(test_thermistor_batch_filter_and_offset);
  RUN_TEST(test_thermistor_outlier_rejection);
  RUN_TEST(test_safety_overtemp_latch_and_hysteresis);
  RUN_TEST(test_safety_sensor_fault_wins);
  RUN_TEST(test_safety_runaway_when_temperature_does_not_rise);
  RUN_TEST(test_safety_no_runaway_when_temperature_rises);
  RUN_TEST(test_safety_manual_runaway);
  RUN_TEST(test_safety_reset_clears_latches);
  RUN_TEST(test_telemetry_ring_wrap_and_copy);
  RUN_TEST(test_uart_ascii_frame_is_byte_exact);
  RUN_TEST(test_uart_binary_frame_is_byte_exact);
  RUN_TEST(test_settings_sanitize);
  RUN_TEST(test_status_pattern_fault_precedence);
  RUN_TEST(test_status_pattern_overtemp_alternates);
  RUN_TEST(test_status_pattern_stale_wins);
  RUN_TEST(test_status_pattern_thermal_colors);
  RUN_TEST(test_status_pattern_boot_white);
  RUN_TEST(test_status_pattern_activity_flash);
  RUN_TEST(test_status_pattern_dashboard_idle);
  RUN_TEST(test_status_pattern_wifi_states);
  return UNITY_END();
}
