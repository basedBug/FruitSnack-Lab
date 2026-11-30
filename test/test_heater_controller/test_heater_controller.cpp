// HeaterController host suite. Everything decision-making is real here: the
// controller, the thermistor, the safety supervisor, the telemetry ring and
// QuickPID. Only the four platform drivers are shadows (test/mocks/platform),
// fed with fixture probe voltages. Fault transitions are asserted through
// the capture logger.
//
// Fixture probe points (NTC100K B3950, 4.7k pull-up, 3.3 V, 12-bit):
//   (985 mV, 1222)  ~150 C   healthy
//   (16 mV, 20)     short    node at the rail, hard fault
//   (3290 mV, 4085) open     node at the rail, hard fault
//   (192 mV, 238)   ~260 C   healthy but over any sane maxTemperature
//   (3103 mV, 3851) ~32 C    cool, below the manual runaway ceiling
#include <unity.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "config/config.h"
#include "control/heater_controller.h"
#include "core/constants.h"
#include "core/settings.h"
#include "core/text.h"
#include "platform/logger.h"

void setUp() {}
void tearDown() {}

namespace {

constexpr uint32_t kStepMs = core::kControlPeriodMs;
constexpr uint64_t kStepUs = static_cast<uint64_t>(kStepMs) * 1000u;
static_assert(kStepMs == core::kControlPeriodMs,
              "the suite steps exactly one control period");
static_assert(kStepUs == static_cast<uint64_t>(core::kControlPeriodMs) * 1000u,
              "the microsecond clock and the millisecond step must agree");

struct Probe {
  float millivolts;
  uint16_t raw;
};

constexpr Probe kHealthy{985.0f, 1222};
constexpr Probe kShort{16.0f, 20};
constexpr Probe kOpen{3290.0f, 4085};
constexpr Probe kHot{192.0f, 238};
constexpr Probe kCool{3103.0f, 3851};

core::Settings benchSettings(float kp = 8.0f, float ki = 0.2f, float kd = 40.0f) {
  core::Settings settings = core::defaultSettings();
  settings.setpointC = 200.0f;
  settings.maxTemperatureC = 250.0f;
  settings.outputLimitPct = 100.0f;
  settings.gains = core::PidGains{kp, ki, kd};
  return settings;
}

// Every test drives the controller with the build-time wiring, so a pin or
// PWM change in config/config.h flows into the suite instead of leaving a
// stale literal behind.
void beginBench(HeaterController &controller,
                const core::Settings &settings = benchSettings()) {
  controller.begin(settings, static_cast<uint8_t>(PIN_NTC),
                   static_cast<uint8_t>(PIN_HEATER_PWM), HEATER_PWM_FREQ_HZ,
                   HEATER_PWM_BITS);
}

void prime(const Probe &probe = kHealthy) {
  g_mockAdc = {probe.millivolts, probe.raw};
  g_mockHeater = {};
  g_mockLog.clear();
  g_mockMillis = 0;
  g_mockMicros = 0;
}

void step(HeaterController &controller, uint32_t nowMs) {
  g_mockMicros += kStepUs;
  controller.update(nowMs);
}

core::Command modeCommand(core::Mode mode) {
  core::Command command;
  command.type = core::Command::Type::SetMode;
  command.mode = mode;
  return command;
}

core::Command valueCommand(core::Command::Type type, float value) {
  core::Command command;
  command.type = type;
  command.value = value;
  return command;
}

size_t logCount(LogLevel level, const char *needle) {
  size_t hits = 0;
  for (const MockLogEntry &entry : g_mockLog) {
    if (entry.level == level && std::strstr(entry.text.c_str(), needle) != nullptr) {
      ++hits;
    }
  }
  return hits;
}

}  // namespace

static void test_begin_initial_state() {
  prime();
  HeaterController controller;
  controller.begin(benchSettings(), static_cast<uint8_t>(PIN_NTC),
                   static_cast<uint8_t>(PIN_HEATER_PWM), HEATER_PWM_FREQ_HZ,
                   HEATER_PWM_BITS);

  const core::State state = controller.state(0);
  TEST_ASSERT_EQUAL_UINT32(0, state.seq);
  TEST_ASSERT_EQUAL_UINT32(0, state.uptimeMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Mode::Off), static_cast<int>(state.mode));
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Off), static_cast<int>(state.phase));
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(state.fault));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, state.outputPct);
  TEST_ASSERT_FALSE(state.heaterOn);
  TEST_ASSERT_TRUE(state.pwmReady);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 250.0f, state.maxTemperatureC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.0f, state.gains.kp);
  char expected[64];
  std::snprintf(expected, sizeof(expected),
                "control: ntc=GPIO%u heater=GPIO%u",
                static_cast<unsigned>(PIN_NTC),
                static_cast<unsigned>(PIN_HEATER_PWM));
  TEST_ASSERT_TRUE(logCount(LogLevel::Info, expected) == 1);
}

static void test_update_reports_healthy_state() {
  prime();
  HeaterController controller;
  beginBench(controller);

  step(controller, kStepMs);
  const core::State state = controller.state(kStepMs);
  TEST_ASSERT_EQUAL_UINT32(1, state.seq);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Off), static_cast<int>(state.phase));
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, state.temperatureC);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, state.temperatureRawC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, state.outputPct);
  TEST_ASSERT_FALSE(state.heaterOn);
  TEST_ASSERT_TRUE(state.sensor.valid);
  TEST_ASSERT_EQUAL(static_cast<int>(core::SensorStatus::Ok),
                    static_cast<int>(state.sensor.status));
  TEST_ASSERT_EQUAL_UINT32(0, state.loopHz);
}

static void test_loop_hz_window() {
  prime();
  HeaterController controller;
  beginBench(controller);

  // 20 updates at exact 50 ms spacing: the 1 s window closes at t=1000.
  for (uint32_t t = kStepMs; t <= 1000; t += kStepMs) {
    step(controller, t);
  }
  TEST_ASSERT_EQUAL_UINT32(20, controller.state(1000).loopHz);
}

static void test_mode_refused_without_pwm() {
  prime();
  HeaterController controller;
  beginBench(controller);
  g_mockHeater.ready = false;

  step(controller, kStepMs);
  // Dead LEDC channel synthesizes the fault and announces it.
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::PwmFailure),
                    static_cast<int>(controller.state(kStepMs).fault));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: pwm-failure") == 1);

  controller.handle(modeCommand(core::Mode::Pid));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "mode refused: pwm output is not ready") == 1);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Mode::Off),
                    static_cast<int>(controller.state(kStepMs).mode));
}

static void test_mode_refused_under_sensor_fault() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));

  g_mockAdc = {kShort.millivolts, kShort.raw};
  step(controller, kStepMs);
  controller.handle(modeCommand(core::Mode::Manual));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "mode refused: sensor-short") == 1);
}

static void test_mode_off_always_allowed() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));

  g_mockAdc = {kShort.millivolts, kShort.raw};
  step(controller, kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::SensorShort),
                    static_cast<int>(controller.state(kStepMs).fault));

  // Off is the safety exit: a real transition, never refused, even under
  // fault. The change is logged; no refusal line exists.
  controller.handle(modeCommand(core::Mode::Off));
  TEST_ASSERT_TRUE(logCount(LogLevel::Info, "mode: off") == 1);
  TEST_ASSERT_EQUAL_UINT32(0, logCount(LogLevel::Warn, "mode refused"));
  TEST_ASSERT_EQUAL(static_cast<int>(core::Mode::Off),
                    static_cast<int>(controller.state(kStepMs).mode));
}

static void test_pid_drives_within_output_limit() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));

  step(controller, kStepMs);
  // kp 8, error 50: the PID asks for 410 %, the limit clamps to 100.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, controller.state(kStepMs).outputPct);
  TEST_ASSERT_EQUAL_UINT32(255, g_mockHeater.count);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Heating),
                    static_cast<int>(controller.state(kStepMs).phase));

  core::Settings limited = benchSettings();
  limited.outputLimitPct = 40.0f;
  core::Command apply;
  apply.type = core::Command::Type::ApplySettings;
  apply.settings = limited;
  controller.handle(apply);
  step(controller, 2 * kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, controller.state(2 * kStepMs).outputPct);
  TEST_ASSERT_EQUAL_UINT32(102, g_mockHeater.count);
}

static void test_output_limit_zero_pins_drive() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));
  step(controller, kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, controller.state(kStepMs).outputPct);

  // A zero output limit is a legal configuration (settings floor is 0). The
  // drive must go to zero and stay there while the PID keeps asking for
  // hundreds of percent.
  core::Settings pinned = benchSettings();
  pinned.outputLimitPct = 0.0f;
  core::Command apply;
  apply.type = core::Command::Type::ApplySettings;
  apply.settings = pinned;
  controller.handle(apply);
  step(controller, 2 * kStepMs);
  step(controller, 3 * kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(3 * kStepMs).outputPct);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockHeater.count);
  TEST_ASSERT_FALSE(controller.state(3 * kStepMs).heaterOn);
}

static void test_manual_duty_and_off() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Manual));
  controller.handle(valueCommand(core::Command::Type::SetManualDuty, 55.5f));

  step(controller, kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 55.5f, controller.state(kStepMs).outputPct);
  TEST_ASSERT_EQUAL_UINT32(142, g_mockHeater.count);
  TEST_ASSERT_TRUE(controller.state(kStepMs).heaterOn);

  controller.handle(valueCommand(core::Command::Type::SetManualDuty, std::nan("")));
  step(controller, 2 * kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(2 * kStepMs).outputPct);

  controller.handle(modeCommand(core::Mode::Off));
  step(controller, 3 * kStepMs);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockHeater.count);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(3 * kStepMs).outputPct);
}

static void test_heater_on_at_single_count() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Manual));

  // 0.2 % of 255 rounds to one count: the heater is genuinely on.
  controller.handle(valueCommand(core::Command::Type::SetManualDuty, 0.2f));
  step(controller, kStepMs);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockHeater.count);
  TEST_ASSERT_TRUE(controller.state(kStepMs).heaterOn);

  // 0.1 % rounds to zero counts: off.
  controller.handle(valueCommand(core::Command::Type::SetManualDuty, 0.1f));
  step(controller, 2 * kStepMs);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockHeater.count);
  TEST_ASSERT_FALSE(controller.state(2 * kStepMs).heaterOn);
}

static void test_setpoint_clamps() {
  prime();
  HeaterController controller;
  beginBench(controller);

  controller.handle(valueCommand(core::Command::Type::SetSetpoint, 999.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 250.0f, controller.state(0).setpointC);

  controller.handle(valueCommand(core::Command::Type::SetSetpoint, -50.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(0).setpointC);

  controller.handle(valueCommand(core::Command::Type::SetSetpoint, std::nan("")));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(0).setpointC);
}

static void test_setgains_sanitizes_and_applies() {
  prime();
  HeaterController controller;
  beginBench(controller);

  core::Command gains;
  gains.type = core::Command::Type::SetGains;
  gains.gains = core::PidGains{-5.0f, 0.2f, 40.0f};
  controller.handle(gains);

  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(0).gains.kp);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, controller.state(0).gains.ki);
}

static void test_sensor_fault_cuts_and_announces() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));
  step(controller, kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, controller.state(kStepMs).outputPct);

  g_mockAdc = {kShort.millivolts, kShort.raw};
  step(controller, 2 * kStepMs);
  const core::State faulted = controller.state(2 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::SensorShort),
                    static_cast<int>(faulted.fault));
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Fault),
                    static_cast<int>(faulted.phase));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, faulted.outputPct);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockHeater.count);
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: sensor-short") == 1);

  // Healing clears the fault and the drive resumes without a reboot.
  g_mockAdc = {kHealthy.millivolts, kHealthy.raw};
  step(controller, 3 * kStepMs);
  const core::State resumed = controller.state(3 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(resumed.fault));
  TEST_ASSERT_TRUE(logCount(LogLevel::Info, "fault cleared: sensor-short") == 1);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, resumed.outputPct);
  TEST_ASSERT_TRUE(resumed.heaterOn);
}

static void test_sensor_supersession_announces_new_kind_only() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));

  g_mockAdc = {kShort.millivolts, kShort.raw};
  step(controller, kStepMs);
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: sensor-short") == 1);

  // The kind is recomputed every cycle: short can swap straight to open
  // without a healthy reading in between. The log names the new fault and
  // never prints a clearing line for the old one.
  g_mockAdc = {kOpen.millivolts, kOpen.raw};
  step(controller, 2 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::SensorOpen),
                    static_cast<int>(controller.state(2 * kStepMs).fault));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: sensor-open") == 1);
  TEST_ASSERT_EQUAL_UINT32(0, logCount(LogLevel::Info, "fault cleared"));
}

static void test_overtemp_latches_and_clears() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));
  step(controller, kStepMs);

  // The EMA needs several hot batches before the reading crosses the
  // limit: ~260 C reached from 150 C in a few 25 % steps.
  g_mockAdc = {kHot.millivolts, kHot.raw};
  bool latched = false;
  uint32_t t = kStepMs;
  for (int i = 0; i < 10 && !latched; ++i) {
    t += kStepMs;
    step(controller, t);
    latched = controller.state(t).fault == core::FaultReason::Overtemp;
  }
  TEST_ASSERT_TRUE(latched);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, controller.state(t).outputPct);
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: overtemp") == 1);

  // Still hot: latched, and no second announcement.
  t += kStepMs;
  step(controller, t);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Overtemp),
                    static_cast<int>(controller.state(t).fault));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: overtemp") == 1);

  // Back to 150 C, below the 5 C clear margin: announced clear.
  g_mockAdc = {kHealthy.millivolts, kHealthy.raw};
  bool cleared = false;
  for (int i = 0; i < 10 && !cleared; ++i) {
    t += kStepMs;
    step(controller, t);
    cleared = controller.state(t).fault == core::FaultReason::None;
  }
  TEST_ASSERT_TRUE(cleared);
  TEST_ASSERT_TRUE(logCount(LogLevel::Info, "fault cleared: overtemp") == 1);
}

static void test_runaway_latches_in_pid() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));

  // Flat 150 C, setpoint 200, full output: demanding heat that never comes.
  bool tripped = false;
  bool midWindowClean = false;
  for (uint32_t t = kStepMs; t <= core::kRunawayPidWindowMs + 2 * kStepMs;
       t += kStepMs) {
    step(controller, t);
    if (t == core::kRunawayPidWindowMs / 2) {
      midWindowClean =
          controller.state(t).fault == core::FaultReason::None;
    }
    if (controller.state(t).fault == core::FaultReason::Runaway) {
      tripped = true;
      break;
    }
  }
  TEST_ASSERT_TRUE(midWindowClean);
  TEST_ASSERT_TRUE(tripped);
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: runaway") == 1);

  // Latched: further updates keep the fault, and mode changes are refused.
  step(controller, core::kRunawayPidWindowMs + 3 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::Runaway),
                    static_cast<int>(controller.state(
                        core::kRunawayPidWindowMs + 3 * kStepMs).fault));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: runaway") == 1);
  controller.handle(modeCommand(core::Mode::Pid));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "mode refused: runaway") == 1);
  controller.handle(modeCommand(core::Mode::Off));
  TEST_ASSERT_TRUE(logCount(LogLevel::Info, "mode: off") == 1);
}

static void test_manual_runaway_latches() {
  prime(kCool);
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Manual));
  controller.handle(valueCommand(core::Command::Type::SetManualDuty, 100.0f));

  // Manual at 100 % below 100 C: the 300 s window elapses with no rise.
  // Arming happens one cycle after the mode change (safety sees the output
  // of the previous cycle), so the window closes just past 300 s.
  bool tripped = false;
  for (uint32_t t = kStepMs;
       t <= core::kRunawayManualWindowMs + 4 * kStepMs; t += kStepMs) {
    step(controller, t);
    if (controller.state(t).fault == core::FaultReason::Runaway) {
      tripped = true;
      break;
    }
  }
  TEST_ASSERT_TRUE(tripped);
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: runaway") == 1);
}

static void test_pwm_failure_and_sensor_priority() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));
  step(controller, kStepMs);

  g_mockHeater.ready = false;
  step(controller, 2 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::PwmFailure),
                    static_cast<int>(controller.state(2 * kStepMs).fault));
  TEST_ASSERT_FALSE(controller.state(2 * kStepMs).heaterOn);
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: pwm-failure") == 1);

  // A real sensor fault outranks the synthesized one: the announcement names
  // the sensor kind, with no clearing line for the PWM fault in between.
  g_mockAdc = {kShort.millivolts, kShort.raw};
  step(controller, 3 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::SensorShort),
                    static_cast<int>(controller.state(3 * kStepMs).fault));
  TEST_ASSERT_TRUE(logCount(LogLevel::Warn, "fault: sensor-short") == 1);
  TEST_ASSERT_EQUAL_UINT32(0, logCount(LogLevel::Info, "fault cleared"));
}

static void test_apply_settings_bumpless_mid_hold() {
  prime();
  core::Settings settings = benchSettings(0.2f, 0.5f, 0.0f);
  HeaterController controller;
  beginBench(controller, settings);
  controller.handle(modeCommand(core::Mode::Pid));

  // Build the integrator at ~150 C with a 50-degree error. QuickPID scales
  // ki by the sample period, so the integrator grows slowly; the exact value
  // does not matter here, only that the drive is well above zero.
  step(controller, kStepMs);
  step(controller, 2 * kStepMs);
  step(controller, 3 * kStepMs);
  // state() is always a snapshot of NOW, so capture the driving output
  // before moving on.
  const float driving = controller.state(3 * kStepMs).outputPct;
  TEST_ASSERT_GREATER_THAN_FLOAT(10.0f, driving);

  // Match the setpoint to the measured temperature: error 0, the
  // integrator alone carries the duty (and the P term falls away).
  const float holding = controller.state(3 * kStepMs).temperatureC;
  controller.handle(valueCommand(core::Command::Type::SetSetpoint, holding));
  step(controller, 4 * kStepMs);
  const float before = controller.state(4 * kStepMs).outputPct;
  TEST_ASSERT_GREATER_THAN_FLOAT(0.0f, before);
  TEST_ASSERT_LESS_THAN_FLOAT(driving, before);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::AtSetpoint),
                    static_cast<int>(controller.state(4 * kStepMs).phase));

  // An unrelated config write must not cost an integrator rebuild. The
  // applied settings carry the current setpoint (a config write always
  // applies the whole block - setpoint included), so the hold continues.
  core::copyText(settings.hostname, sizeof(settings.hostname), "bench");
  settings.setpointC = holding;
  core::Command apply;
  apply.type = core::Command::Type::ApplySettings;
  apply.settings = settings;
  controller.handle(apply);
  step(controller, 5 * kStepMs);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, before, controller.state(5 * kStepMs).outputPct);
}

static void test_phase_boundaries() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));

  controller.handle(valueCommand(core::Command::Type::SetSetpoint, 151.5f));
  step(controller, kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Heating),
                    static_cast<int>(controller.state(kStepMs).phase));

  controller.handle(valueCommand(core::Command::Type::SetSetpoint, 150.5f));
  step(controller, 2 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::AtSetpoint),
                    static_cast<int>(controller.state(2 * kStepMs).phase));

  // The exact edge |150 - 149| == 1.0 counts as at-setpoint.
  controller.handle(valueCommand(core::Command::Type::SetSetpoint, 149.0f));
  step(controller, 3 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::AtSetpoint),
                    static_cast<int>(controller.state(3 * kStepMs).phase));

  // Above setpoint with no drive: cooling.
  controller.handle(valueCommand(core::Command::Type::SetSetpoint, 148.5f));
  step(controller, 4 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Cooling),
                    static_cast<int>(controller.state(4 * kStepMs).phase));

  // Above setpoint WITH drive: heating.
  controller.handle(modeCommand(core::Mode::Manual));
  controller.handle(valueCommand(core::Command::Type::SetManualDuty, 50.0f));
  step(controller, 5 * kStepMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Heating),
                    static_cast<int>(controller.state(5 * kStepMs).phase));
}

static void test_state_snapshot_all_fields() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));
  step(controller, kStepMs);

  const core::State state = controller.state(999);
  TEST_ASSERT_EQUAL_UINT32(1, state.seq);
  TEST_ASSERT_EQUAL_UINT32(999, state.uptimeMs);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Mode::Pid), static_cast<int>(state.mode));
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Heating), static_cast<int>(state.phase));
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(state.fault));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, state.setpointC);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, state.temperatureC);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, state.temperatureRawC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, state.outputPct);
  TEST_ASSERT_TRUE(state.heaterOn);
  TEST_ASSERT_TRUE(state.pwmReady);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 250.0f, state.maxTemperatureC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.0f, state.gains.kp);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, state.gains.ki);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, state.gains.kd);
  // QuickPID terms: pTerm = kp*error; under saturation the conditional
  // anti-windup (QuickPID.cpp:101-106) replaces the stored I term with the
  // constrained output, so terms.i reports the clamp value here, not
  // ki*dt*error. The D term is zero on the first compute (lastInput seeded).
  const float error = 200.0f - state.temperatureC;
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.0f * error, state.terms.p);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, state.terms.i);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, state.terms.d);
  TEST_ASSERT_TRUE(state.terms.saturated);
  TEST_ASSERT_EQUAL(static_cast<int>(core::SensorStatus::Ok),
                    static_cast<int>(state.sensor.status));
  TEST_ASSERT_TRUE(state.sensor.valid);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 985.0f, state.sensor.adcMillivolts);
  TEST_ASSERT_EQUAL_UINT32(1222, state.sensor.adcRaw);
  // 985 mV on a 3V3/4.7k divider puts the NTC at ~2000 ohms (~150 C).
  TEST_ASSERT_FLOAT_WITHIN(5.0f, 2000.0f, state.sensor.resistanceOhms);
  TEST_ASSERT_EQUAL_UINT32(0, state.loopHz);
}

static void test_telemetry_gating_and_content() {
  prime();
  HeaterController controller;
  beginBench(controller);

  // First update pushes immediately, then once per telemetry period.
  constexpr uint32_t kEnd = kStepMs + 2 * core::kTelemetryPeriodMs;
  for (uint32_t t = kStepMs; t <= kEnd; t += kStepMs) {
    step(controller, t);
  }
  core::Sample samples[10];
  TEST_ASSERT_EQUAL_UINT32(3, controller.copyTelemetryRecent(samples, 10));
  TEST_ASSERT_EQUAL_UINT32(kStepMs, samples[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(kStepMs + core::kTelemetryPeriodMs, samples[1].tMs);
  TEST_ASSERT_EQUAL_UINT32(kStepMs + 2 * core::kTelemetryPeriodMs,
                           samples[2].tMs);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 150.0f, samples[2].temperatureC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, samples[2].setpointC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, samples[2].outputPct);

  // The dashboard resync window: only strictly newer samples.
  TEST_ASSERT_EQUAL_UINT32(
      2, controller.copyTelemetrySince(core::kTelemetryPeriodMs, samples, 10));
  TEST_ASSERT_EQUAL_UINT32(kStepMs + core::kTelemetryPeriodMs,
                           samples[0].tMs);
  // since == 0 asks for the newest window, not the whole ring.
  TEST_ASSERT_EQUAL_UINT32(3, controller.copyTelemetrySince(0, samples, 10));

  controller.clearTelemetry();
  TEST_ASSERT_EQUAL_UINT32(0, controller.copyTelemetryRecent(samples, 10));
}

static void test_telemetry_ring_wrap() {
  prime();
  HeaterController controller;
  beginBench(controller);

  // One push per step, at twice the telemetry gate so every step records.
  // The ring keeps the newest core::kTelemetryCapacity samples.
  constexpr uint32_t kSpacing = 2 * core::kTelemetryPeriodMs;
  constexpr uint32_t kPushes = core::kTelemetryCapacity + 50;
  for (uint32_t i = 0; i < kPushes; ++i) {
    step(controller, kStepMs + i * kSpacing);
  }
  core::Sample samples[core::kTelemetryCapacity];
  TEST_ASSERT_EQUAL_UINT32(core::kTelemetryCapacity,
                           controller.copyTelemetryRecent(samples, kPushes));
  const uint32_t oldest =
      kStepMs + (kPushes - core::kTelemetryCapacity) * kSpacing;
  TEST_ASSERT_EQUAL_UINT32(oldest, samples[0].tMs);
  TEST_ASSERT_EQUAL_UINT32(core::kTelemetryCapacity - 1,
                           controller.copyTelemetrySince(oldest, samples,
                                                         kPushes));
}

static void test_same_mode_is_a_noop() {
  prime();
  HeaterController controller;
  beginBench(controller);

  controller.handle(modeCommand(core::Mode::Pid));
  controller.handle(modeCommand(core::Mode::Pid));
  TEST_ASSERT_TRUE(logCount(LogLevel::Info, "mode: pid") == 1);
}

static void test_rebegin_resets_everything() {
  prime();
  HeaterController controller;
  beginBench(controller);
  controller.handle(modeCommand(core::Mode::Pid));
  step(controller, kStepMs);
  controller.handle(modeCommand(core::Mode::Off));

  beginBench(controller);
  const core::State state = controller.state(0);
  TEST_ASSERT_EQUAL(static_cast<int>(core::Mode::Off), static_cast<int>(state.mode));
  TEST_ASSERT_EQUAL(static_cast<int>(core::Phase::Off), static_cast<int>(state.phase));
  TEST_ASSERT_EQUAL(static_cast<int>(core::FaultReason::None),
                    static_cast<int>(state.fault));
  TEST_ASSERT_EQUAL_UINT32(0, state.seq);
  core::Sample samples[4];
  TEST_ASSERT_EQUAL_UINT32(0, controller.copyTelemetryRecent(samples, 4));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_begin_initial_state);
  RUN_TEST(test_update_reports_healthy_state);
  RUN_TEST(test_loop_hz_window);
  RUN_TEST(test_mode_refused_without_pwm);
  RUN_TEST(test_mode_refused_under_sensor_fault);
  RUN_TEST(test_mode_off_always_allowed);
  RUN_TEST(test_pid_drives_within_output_limit);
  RUN_TEST(test_output_limit_zero_pins_drive);
  RUN_TEST(test_manual_duty_and_off);
  RUN_TEST(test_heater_on_at_single_count);
  RUN_TEST(test_setpoint_clamps);
  RUN_TEST(test_setgains_sanitizes_and_applies);
  RUN_TEST(test_sensor_fault_cuts_and_announces);
  RUN_TEST(test_sensor_supersession_announces_new_kind_only);
  RUN_TEST(test_overtemp_latches_and_clears);
  RUN_TEST(test_runaway_latches_in_pid);
  RUN_TEST(test_manual_runaway_latches);
  RUN_TEST(test_pwm_failure_and_sensor_priority);
  RUN_TEST(test_apply_settings_bumpless_mid_hold);
  RUN_TEST(test_phase_boundaries);
  RUN_TEST(test_state_snapshot_all_fields);
  RUN_TEST(test_telemetry_gating_and_content);
  RUN_TEST(test_telemetry_ring_wrap);
  RUN_TEST(test_same_mode_is_a_noop);
  RUN_TEST(test_rebegin_resets_everything);
  return UNITY_END();
}
