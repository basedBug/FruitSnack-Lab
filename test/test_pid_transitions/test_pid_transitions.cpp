// PID transition semantics, pinned against the real QuickPID source.
// PidController is compiled here exactly as in firmware; QuickPID.cpp is
// compiled for real with the test/mocks/Arduino.h shim (micros + constrain).
// The clock is g_mockMicros, advanced by tick() = one 50 ms control cycle.
#include <unity.h>

#include <cmath>

#include "QuickPID.h"
#include "control/pid_controller.h"
#include "core/constants.h"
#include "core/types.h"

// Definition lives in the Arduino.h shim; QuickPID.o carries it into every
// test binary that links the library.
extern uint32_t g_mockMicros;

void setUp() {}
void tearDown() {}

static constexpr uint32_t kCycleUs = 50000;
static_assert(kCycleUs == core::kControlPeriodMs * 1000u,
              "one tick is exactly one control period");

static void tick() { g_mockMicros += kCycleUs; }

// Repeated same-mode flips must not re-seed the integrator: after the first
// transition, each cycle only adds one integral step to the output. compute()
// flips every cycle now, so this pins the no-op property it relies on.
static void test_flip_same_mode_does_not_reseed() {
  PidController pid;
  pid.setOutputLimit(100.0f);
  pid.configure({2.0f, 0.2f, 0.0f});
  pid.reset();

  tick();
  const float first = pid.compute(30.0f, 25.0f);  // transition seeds from zero
  // pTerm plus the first integral step: the transition seeds the integrator
  // with *myOutput, then this same Compute adds one step on top.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.05f, first);

  tick();
  const float second = pid.compute(30.0f, 25.0f);
  tick();
  const float third = pid.compute(30.0f, 25.0f);

  // One integral step per cycle: ki * dt * error = 0.2 * 0.05 * 5. A
  // re-seed would instead snap the accumulator to the full output.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.05f, second - first);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.05f, third - second);
}

// The manual→automatic transition copies the live pointers into the PID
// state: the seed comes from *myOutput and lastInput comes from *myInput,
// so dOnMeas starts clean on the first automatic cycle.
static void test_transition_seeds_from_live_pointers() {
  float input = 180.0f;
  float output = 37.0f;
  float setpoint = 200.0f;
  QuickPID raw(&input, &output, &setpoint, 8.0f, 0.2f, 40.0f,
               QuickPID::pMode::pOnError, QuickPID::dMode::dOnMeas,
               QuickPID::iAwMode::iAwCondition, QuickPID::Action::direct);
  raw.SetOutputLimits(0.0f, 100.0f);
  raw.SetSampleTimeUs(kCycleUs);
  raw.SetMode(QuickPID::Control::manual);

  tick();
  raw.SetMode(QuickPID::Control::automatic);  // transition: Initialize()
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 37.0f, raw.GetOutputSum());

  tick();
  raw.Compute();
  // lastInput was seeded from the live input, so the first cycle is clean.
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, raw.GetDterm());
  // output = seed 37 + kp * error 160, clamped to the limit.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, output);
}

// A (re)entry must seed the live measurement BEFORE flipping: the transition
// then copies the fresh input into lastInput and the first dOnMeas cycle is
// clean even straight after a reset. The old order (flip, then seed) produced
// a -kd * temperature derivative transient on every post-fault resume.
static void test_seed_then_flip_gives_clean_first_cycle() {
  PidController pid;
  pid.setOutputLimit(100.0f);
  pid.configure({2.0f, 0.2f, 40.0f});
  pid.reset();  // zeroed input_ and the QuickPID lastInput

  tick();
  pid.compute(30.0f, 25.0f);  // seeds input first, then flips
  const core::PidTerms t = pid.terms();
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, t.d);  // -kd * (25 - lastInput 25)
}

// Reset pre-arms the sample clock, so the first compute after a reset runs
// immediately instead of losing a cycle to the gate.
static void test_reset_prearms_clock() {
  PidController pid;
  pid.setOutputLimit(100.0f);
  pid.configure({2.0f, 0.2f, 0.0f});
  pid.reset();

  tick();
  const float first = pid.compute(30.0f, 25.0f);
  // Fired: pTerm plus the first integral step. A gated-out first compute
  // would return the untouched output instead.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.05f, first);
}

// A zero ki has no integrator to carry bumplessly: configure() resets, and
// the following transition seeds from the zeroed output, so the controller
// runs pure PD from zero instead of freezing the old output as a bias.
static void test_ki_zero_runs_pure_pd() {
  PidController pid;
  pid.setOutputLimit(100.0f);
  pid.configure({2.0f, 0.2f, 0.0f});
  pid.reset();

  tick();
  pid.compute(30.0f, 25.0f);
  tick();
  pid.compute(30.0f, 25.0f);  // output ≈ 10.05

  pid.configure({2.0f, 0.0f, 0.0f});  // guard: reset for a zero ki
  pid.setAutomatic(false);            // as SetGains does
  tick();
  const float pd = pid.compute(30.0f, 25.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, pd);  // no 10.05 bias carried

  tick();
  const float pdAgain = pid.compute(30.0f, 25.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 10.0f, pdAgain);  // and it stays put
}

// Library fact pinned: SetTunings wipes the accumulated integrator when the
// requested Ki is zero (QuickPID.cpp SetTunings). If an update ever changes
// this, the zero-ki guard in PidController::configure needs a second look.
static void test_ki_zero_wipe_is_library_fact() {
  float input = 25.0f;
  float output = 0.0f;
  float setpoint = 30.0f;
  QuickPID raw(&input, &output, &setpoint, 2.0f, 0.2f, 0.0f,
               QuickPID::pMode::pOnError, QuickPID::dMode::dOnMeas,
               QuickPID::iAwMode::iAwCondition, QuickPID::Action::direct);
  raw.SetOutputLimits(0.0f, 100.0f);
  raw.SetSampleTimeUs(kCycleUs);
  raw.SetMode(QuickPID::Control::automatic);  // seeds outputSum from output 0
  tick();
  raw.Compute();
  tick();
  raw.Compute();
  TEST_ASSERT_TRUE(raw.GetOutputSum() > 0.05f);  // accumulated two steps

  raw.SetTunings(2.0f, 0.0f, 0.0f, QuickPID::pMode::pOnError,
                 QuickPID::dMode::dOnMeas, QuickPID::iAwMode::iAwCondition);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, raw.GetOutputSum());  // wiped
}

// Windup is bounded by construction: the accumulator is hard-clamped to the
// output limits inside every Compute, so a persistent large error can never
// grow the drive beyond the configured limit.
static void test_output_sum_hard_clamped() {
  float input = 25.0f;
  float output = 0.0f;
  float setpoint = 200.0f;
  QuickPID raw(&input, &output, &setpoint, 2.0f, 5.0f, 0.0f,
               QuickPID::pMode::pOnError, QuickPID::dMode::dOnMeas,
               QuickPID::iAwMode::iAwCondition, QuickPID::Action::direct);
  raw.SetOutputLimits(0.0f, 100.0f);
  raw.SetSampleTimeUs(kCycleUs);
  raw.SetMode(QuickPID::Control::automatic);

  for (int i = 0; i < 200; ++i) {
    tick();
    raw.Compute();
    TEST_ASSERT_TRUE(output <= 100.0f);
    TEST_ASSERT_TRUE(output >= 0.0f);
  }
  TEST_ASSERT_TRUE(raw.GetOutputSum() <= 100.0f);
}

// Sub-gate calls hold the output: the compute gate skips early calls, the
// output is untouched, and the next gate-sized step resumes integration
// exactly one step beyond where it left off.
static void test_gate_boundary_holds_output() {
  PidController pid;
  pid.setOutputLimit(100.0f);
  pid.configure({2.0f, 0.2f, 0.0f});
  pid.reset();

  tick();
  const float fired = pid.compute(30.0f, 25.0f);  // 10.05

  g_mockMicros += kCycleUs / 2;  // 25 ms: below the gate
  const float held = pid.compute(30.0f, 25.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, fired, held);

  tick();  // crosses the gate
  const float resumed = pid.compute(30.0f, 25.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, fired + 0.05f, resumed);
}

// Non-finite inputs hold the last output instead of feeding garbage into
// the PID. The control task isfinite-guards its measurements too, so this
// pins the second line of defence.
static void test_nonfinite_input_holds_output() {
  PidController pid;
  pid.setOutputLimit(100.0f);
  pid.configure({2.0f, 0.2f, 0.0f});
  pid.reset();

  tick();
  const float fired = pid.compute(30.0f, 25.0f);

  tick();
  TEST_ASSERT_FLOAT_WITHIN(0.001f, fired, pid.compute(std::nan(""), 25.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, fired, pid.compute(30.0f, std::nan("")));
}

// setOutputLimit clamps its argument into [0, 100]: oversized, non-finite
// and negative values all land on a sane boundary instead of corrupting
// the drive clamp.
static void test_output_limit_clamps() {
  PidController pid;
  pid.setOutputLimit(40.0f);
  pid.configure({2.0f, 0.0f, 0.0f});
  pid.reset();

  tick();
  // kp 2 * error 175 saturates immediately.
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, pid.compute(200.0f, 25.0f));

  pid.setOutputLimit(150.0f);
  tick();
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, pid.compute(200.0f, 25.0f));

  pid.setOutputLimit(std::nan(""));
  tick();
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, pid.compute(200.0f, 25.0f));

  pid.setOutputLimit(-5.0f);
  tick();
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, pid.compute(200.0f, 25.0f));
}

// The saturated flag reports which end of the clamp the drive is pinned
// against, and stays quiet when the drive is merely moving.
static void test_terms_saturated_reports_pin_direction() {
  PidController pid;
  pid.setOutputLimit(40.0f);
  pid.configure({2.0f, 0.0f, 0.0f});
  pid.reset();

  tick();
  pid.compute(200.0f, 25.0f);
  TEST_ASSERT_TRUE(pid.terms().saturated);  // pinned high, still asking for more

  tick();
  pid.compute(0.0f, 25.0f);
  TEST_ASSERT_TRUE(pid.terms().saturated);  // pinned low, asking for less

  pid.configure({0.2f, 0.0f, 0.0f});
  tick();
  pid.compute(30.0f, 25.0f);  // output 1.0: driving, but not pinned
  TEST_ASSERT_FALSE(pid.terms().saturated);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_flip_same_mode_does_not_reseed);
  RUN_TEST(test_transition_seeds_from_live_pointers);
  RUN_TEST(test_seed_then_flip_gives_clean_first_cycle);
  RUN_TEST(test_reset_prearms_clock);
  RUN_TEST(test_ki_zero_runs_pure_pd);
  RUN_TEST(test_ki_zero_wipe_is_library_fact);
  RUN_TEST(test_output_sum_hard_clamped);
  RUN_TEST(test_gate_boundary_holds_output);
  RUN_TEST(test_nonfinite_input_holds_output);
  RUN_TEST(test_output_limit_clamps);
  RUN_TEST(test_terms_saturated_reports_pin_direction);
  return UNITY_END();
}
