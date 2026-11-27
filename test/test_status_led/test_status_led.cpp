#include <unity.h>

#include "platform/status_led.h"

void setUp() {}
void tearDown() {}

namespace {

StatusLed::Inputs ledInputs(
    const core::State &state,
    core::WifiState wifi = core::WifiState::Connected,
    uint32_t nowMs = 0) {
  return StatusLed::Inputs{state, wifi, nowMs};
}

FakeNeoPixel render(const StatusLed::Inputs &in) {
  StatusLed led;
  if (!led.begin()) return {};
  led.update(in);
  return fakeNeoPixel;
}

}  // namespace

static void test_status_led_fault_is_red_pulse() {
  core::State state;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::Heating;
  state.fault = core::FaultReason::Runaway;
  state.outputPct = 100.0f;

  // A fault outranks the boot flash.
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 500);
  in.booting = true;
  FakeNeoPixel peak = render(in);
  TEST_ASSERT_EQUAL_UINT8(255, peak.r);
  TEST_ASSERT_EQUAL_UINT8(0, peak.g);
  TEST_ASSERT_EQUAL_UINT8(0, peak.b);

  // Trough of the pulse: dim red, never black, never another hue.
  in.nowMs = 0;
  FakeNeoPixel trough = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, trough.r);
  TEST_ASSERT_LESS_THAN_UINT8(255, trough.r);
  TEST_ASSERT_EQUAL_UINT8(0, trough.g);
  TEST_ASSERT_EQUAL_UINT8(0, trough.b);
}

static void test_status_led_faults_share_one_pattern() {
  const core::FaultReason faults[] = {
      core::FaultReason::Runaway, core::FaultReason::Overtemp,
      core::FaultReason::PwmFailure, core::FaultReason::SensorOpen};

  core::State reference;
  reference.fault = faults[0];
  const FakeNeoPixel refTrough = render(ledInputs(reference, core::WifiState::Connected, 0));
  const FakeNeoPixel refPeak = render(ledInputs(reference, core::WifiState::Connected, 500));

  for (const core::FaultReason fault : faults) {
    core::State state;
    state.fault = fault;
    const FakeNeoPixel trough = render(ledInputs(state, core::WifiState::Connected, 0));
    const FakeNeoPixel peak = render(ledInputs(state, core::WifiState::Connected, 500));
    TEST_ASSERT_EQUAL_UINT8(refTrough.r, trough.r);
    TEST_ASSERT_EQUAL_UINT8(refTrough.g, trough.g);
    TEST_ASSERT_EQUAL_UINT8(refTrough.b, trough.b);
    TEST_ASSERT_EQUAL_UINT8(refPeak.r, peak.r);
    TEST_ASSERT_EQUAL_UINT8(refPeak.g, peak.g);
    TEST_ASSERT_EQUAL_UINT8(refPeak.b, peak.b);
  }
}

static void test_status_led_stale_shows_fault_pattern() {
  core::State healthy;
  healthy.mode = core::Mode::Off;

  core::State faulted;
  faulted.fault = core::FaultReason::Overtemp;

  StatusLed::Inputs stale = ledInputs(healthy, core::WifiState::Connected, 0);
  stale.stale = true;
  const FakeNeoPixel staleTrough = render(stale);
  const FakeNeoPixel faultTrough =
      render(ledInputs(faulted, core::WifiState::Connected, 0));

  TEST_ASSERT_EQUAL_UINT8(faultTrough.r, staleTrough.r);
  TEST_ASSERT_EQUAL_UINT8(faultTrough.g, staleTrough.g);
  TEST_ASSERT_EQUAL_UINT8(faultTrough.b, staleTrough.b);

  stale.nowMs = 500;
  const FakeNeoPixel stalePeak = render(stale);
  TEST_ASSERT_EQUAL_UINT8(255, stalePeak.r);
  TEST_ASSERT_EQUAL_UINT8(0, stalePeak.g);
  TEST_ASSERT_EQUAL_UINT8(0, stalePeak.b);
}

static void test_status_led_boot_white() {
  core::State state;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  in.booting = true;
  FakeNeoPixel frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(255, frame.r);
  TEST_ASSERT_EQUAL_UINT8(255, frame.g);
  TEST_ASSERT_EQUAL_UINT8(255, frame.b);

  in.booting = false;
  frame = render(in);
  TEST_ASSERT_FALSE(frame.r == 255 && frame.g == 255 && frame.b == 255);
}

static void test_status_led_at_target_solid_green() {
  core::State state;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::AtSetpoint;
  state.outputPct = 30.0f;  // still trimming at target: readiness wins.

  FakeNeoPixel frame = render(ledInputs(state, core::WifiState::Connected, 0));
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_EQUAL_UINT8(170, frame.g);
  TEST_ASSERT_EQUAL_UINT8(55, frame.b);

  // Solid: the same color at every point of the cycle.
  frame = render(ledInputs(state, core::WifiState::Connected, 999));
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_EQUAL_UINT8(170, frame.g);
  TEST_ASSERT_EQUAL_UINT8(55, frame.b);
}

static void test_status_led_driving_amber_pulse() {
  core::State state;
  state.mode = core::Mode::Manual;
  state.phase = core::Phase::Heating;
  state.outputPct = 50.0f;

  FakeNeoPixel peak = render(ledInputs(state, core::WifiState::Connected, 500));
  TEST_ASSERT_EQUAL_UINT8(255, peak.r);
  TEST_ASSERT_EQUAL_UINT8(120, peak.g);
  TEST_ASSERT_EQUAL_UINT8(0, peak.b);

  FakeNeoPixel trough = render(ledInputs(state, core::WifiState::Connected, 0));
  TEST_ASSERT_GREATER_THAN_UINT8(0, trough.r);
  TEST_ASSERT_LESS_THAN_UINT8(255, trough.r);
  TEST_ASSERT_GREATER_THAN_UINT8(trough.g, trough.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, trough.g);
  TEST_ASSERT_EQUAL_UINT8(0, trough.b);

  // PID driving shows the same frame as manual driving.
  state.mode = core::Mode::Pid;
  state.outputPct = 100.0f;
  const FakeNeoPixel pidPeak =
      render(ledInputs(state, core::WifiState::Connected, 500));
  TEST_ASSERT_EQUAL_UINT8(peak.r, pidPeak.r);
  TEST_ASSERT_EQUAL_UINT8(peak.g, pidPeak.g);
  TEST_ASSERT_EQUAL_UINT8(peak.b, pidPeak.b);
}

static void test_status_led_connecting_blue_pulse_below_thermal() {
  core::State state;
  state.mode = core::Mode::Off;

  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connecting, 600);
  FakeNeoPixel peak = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, peak.r);
  TEST_ASSERT_EQUAL_UINT8(80, peak.g);
  TEST_ASSERT_EQUAL_UINT8(255, peak.b);

  in.nowMs = 0;
  FakeNeoPixel trough = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, trough.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, trough.g);
  TEST_ASSERT_LESS_THAN_UINT8(80, trough.g);
  TEST_ASSERT_GREATER_THAN_UINT8(0, trough.b);

  // Thermal outranks network: driving turns blue into amber.
  state.mode = core::Mode::Manual;
  state.outputPct = 50.0f;
  const FakeNeoPixel driving =
      render(ledInputs(state, core::WifiState::Connecting, 0));
  TEST_ASSERT_GREATER_THAN_UINT8(0, driving.r);
  TEST_ASSERT_EQUAL_UINT8(0, driving.b);
}

static void test_status_led_network_and_idle_breathing() {
  core::State state;
  state.mode = core::Mode::Off;

  // Setup AP and a lost station are the same "no network" breath.
  StatusLed::Inputs ap = ledInputs(state, core::WifiState::Ap, 0);
  const FakeNeoPixel apTrough = render(ap);
  TEST_ASSERT_GREATER_THAN_UINT8(0, apTrough.r);
  TEST_ASSERT_EQUAL_UINT8(0, apTrough.g);
  TEST_ASSERT_GREATER_THAN_UINT8(0, apTrough.b);

  StatusLed::Inputs lost = ledInputs(state, core::WifiState::Disconnected, 0);
  const FakeNeoPixel lostTrough = render(lost);
  TEST_ASSERT_EQUAL_UINT8(apTrough.r, lostTrough.r);
  TEST_ASSERT_EQUAL_UINT8(apTrough.g, lostTrough.g);
  TEST_ASSERT_EQUAL_UINT8(apTrough.b, lostTrough.b);

  ap.nowMs = 1000;
  const FakeNeoPixel apPeak = render(ap);
  TEST_ASSERT_EQUAL_UINT8(120, apPeak.r);
  TEST_ASSERT_EQUAL_UINT8(0, apPeak.g);
  TEST_ASSERT_EQUAL_UINT8(210, apPeak.b);

  // Idle with the network up: green breath.
  const FakeNeoPixel idleTrough =
      render(ledInputs(state, core::WifiState::Connected, 0));
  TEST_ASSERT_EQUAL_UINT8(0, idleTrough.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, idleTrough.g);
  TEST_ASSERT_GREATER_THAN_UINT8(idleTrough.b, idleTrough.g);

  const FakeNeoPixel idlePeak =
      render(ledInputs(state, core::WifiState::Connected, 1200));
  TEST_ASSERT_EQUAL_UINT8(0, idlePeak.r);
  TEST_ASSERT_EQUAL_UINT8(170, idlePeak.g);
  TEST_ASSERT_EQUAL_UINT8(55, idlePeak.b);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_status_led_fault_is_red_pulse);
  RUN_TEST(test_status_led_faults_share_one_pattern);
  RUN_TEST(test_status_led_stale_shows_fault_pattern);
  RUN_TEST(test_status_led_boot_white);
  RUN_TEST(test_status_led_at_target_solid_green);
  RUN_TEST(test_status_led_driving_amber_pulse);
  RUN_TEST(test_status_led_connecting_blue_pulse_below_thermal);
  RUN_TEST(test_status_led_network_and_idle_breathing);
  return UNITY_END();
}
