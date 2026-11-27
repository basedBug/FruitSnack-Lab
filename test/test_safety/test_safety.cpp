#include <unity.h>

#include "core/safety.h"

void setUp() {}
void tearDown() {}

namespace {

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

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_safety_overtemp_latch_and_hysteresis);
  RUN_TEST(test_safety_sensor_fault_wins);
  RUN_TEST(test_safety_runaway_when_temperature_does_not_rise);
  RUN_TEST(test_safety_no_runaway_when_temperature_rises);
  RUN_TEST(test_safety_manual_runaway);
  RUN_TEST(test_safety_reset_clears_latches);
  return UNITY_END();
}
