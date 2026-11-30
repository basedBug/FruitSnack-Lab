#include <unity.h>

#include "core/constants.h"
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

// The runaway detector only supervises a demanding heater. These are the
// false-positive protections: quiet or already-satisfied operation must
// never trip, no matter how long it sits without rising.
static void test_safety_runaway_demand_gates() {
  core::Safety safety;

  // PID below the output floor (20 %) never arms.
  core::SafetyInput quietPid = safetyInput(32.0f, 200.0f, 10.0f, core::Mode::Pid, 0);
  safety.evaluate(quietPid);
  quietPid.nowMs = core::kRunawayPidWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(quietPid)));

  // PID close to target (error below 5 C) never arms.
  core::SafetyInput atTarget = safetyInput(196.0f, 200.0f, 100.0f, core::Mode::Pid, 0);
  safety.evaluate(atTarget);
  atTarget.nowMs = core::kRunawayPidWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(atTarget)));

  // Manual below the output floor (50 %) never arms.
  core::SafetyInput gentleManual =
      safetyInput(32.0f, 0.0f, 30.0f, core::Mode::Manual, 0);
  safety.evaluate(gentleManual);
  gentleManual.nowMs = core::kRunawayManualWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(gentleManual)));

  // Manual at or above the temperature ceiling (100 C) never arms.
  core::SafetyInput hotManual =
      safetyInput(120.0f, 0.0f, 100.0f, core::Mode::Manual, 0);
  safety.evaluate(hotManual);
  hotManual.nowMs = core::kRunawayManualWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(hotManual)));

  // A demand drop disarms the window; re-demand restarts it from that
  // moment instead of accumulating age from the first arming.
  core::SafetyInput input = safetyInput(32.0f, 200.0f, 100.0f, core::Mode::Pid, 0);
  safety.evaluate(input);  // armed at t=0
  input.nowMs = 30000;
  input.outputPct = 5.0f;
  safety.evaluate(input);  // disarm
  input.outputPct = 100.0f;
  safety.evaluate(input);  // re-armed at t=30 s
  input.nowMs = core::kRunawayPidWindowMs;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(safety.evaluate(input)));  // re-armed window still open
  input.nowMs = 90000;
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Runaway),
                    static_cast<int>(safety.evaluate(input)));  // re-armed window elapsed
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_safety_overtemp_latch_and_hysteresis);
  RUN_TEST(test_safety_sensor_fault_wins);
  RUN_TEST(test_safety_runaway_when_temperature_does_not_rise);
  RUN_TEST(test_safety_no_runaway_when_temperature_rises);
  RUN_TEST(test_safety_manual_runaway);
  RUN_TEST(test_safety_reset_clears_latches);
  RUN_TEST(test_safety_runaway_demand_gates);
  return UNITY_END();
}
