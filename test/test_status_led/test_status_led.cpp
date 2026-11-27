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

static void test_status_led_fault_precedence() {
  core::State state;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::Heating;
  state.fault = core::FaultReason::Runaway;
  state.outputPct = 100.0f;

  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  in.booting = true;
  in.activityAgeMs = 0;
  FakeNeoPixel frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(255, frame.r);
  TEST_ASSERT_EQUAL_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.b);

  in.nowMs = 100;
  frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_EQUAL_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.b);
}

static void test_status_led_overtemp_alternates() {
  core::State state;
  state.fault = core::FaultReason::Overtemp;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  FakeNeoPixel red = render(in);
  TEST_ASSERT_EQUAL_UINT8(255, red.r);
  TEST_ASSERT_EQUAL_UINT8(0, red.g);

  in.nowMs = 250;
  FakeNeoPixel amber = render(in);
  TEST_ASSERT_EQUAL_UINT8(255, amber.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, amber.g);
}

static void test_status_led_stale_wins() {
  core::State state;
  state.mode = core::Mode::Off;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  in.stale = true;
  FakeNeoPixel frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(255, frame.r);
  TEST_ASSERT_EQUAL_UINT8(255, frame.g);
  TEST_ASSERT_EQUAL_UINT8(255, frame.b);

  in.nowMs = 60;
  frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_EQUAL_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.b);
}

static void test_status_led_thermal_colors() {
  core::State state;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::AtSetpoint;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  FakeNeoPixel frame = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.g);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);

  state.phase = core::Phase::Cooling;
  frame = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.b);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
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

static void test_status_led_activity_flash() {
  core::State state;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  in.activityAgeMs = 0;
  FakeNeoPixel frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.g);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.b);
  TEST_ASSERT_GREATER_THAN_UINT8(frame.g, frame.b);

  in.activityAgeMs = 100;
  frame = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, frame.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.g);
  TEST_ASSERT_GREATER_THAN_UINT8(0, frame.b);

  in.activityAgeMs = 200;
  frame = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(frame.b, frame.g);
}

static void test_status_led_dashboard_idle() {
  core::State state;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Connected, 0);
  FakeNeoPixel green = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, green.g);
  TEST_ASSERT_GREATER_THAN_UINT8(green.b, green.g);

  in.dashboardConnected = true;
  FakeNeoPixel blue = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, blue.b);
  TEST_ASSERT_GREATER_THAN_UINT8(blue.g, blue.b);
}

static void test_status_led_wifi_states() {
  core::State state;
  StatusLed::Inputs in = ledInputs(state, core::WifiState::Ap, 0);
  FakeNeoPixel dimPurple = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimPurple.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimPurple.b);

  in.nowMs = 1000;
  FakeNeoPixel brightPurple = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(dimPurple.r, brightPurple.r);
  TEST_ASSERT_GREATER_THAN_UINT8(dimPurple.b, brightPurple.b);

  in.wifi = core::WifiState::Connecting;
  in.nowMs = 0;
  FakeNeoPixel dimAmber = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimAmber.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, dimAmber.g);
  in.nowMs = 600;
  FakeNeoPixel brightAmber = render(in);
  TEST_ASSERT_GREATER_THAN_UINT8(dimAmber.r, brightAmber.r);

  in.wifi = core::WifiState::Disconnected;
  in.nowMs = 0;
  FakeNeoPixel lost = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, lost.r);
  TEST_ASSERT_EQUAL_UINT8(80, lost.g);
  TEST_ASSERT_EQUAL_UINT8(255, lost.b);

  in.nowMs = 100;
  FakeNeoPixel base = render(in);
  TEST_ASSERT_EQUAL_UINT8(0, base.r);
  TEST_ASSERT_GREATER_THAN_UINT8(0, base.g);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_status_led_fault_precedence);
  RUN_TEST(test_status_led_overtemp_alternates);
  RUN_TEST(test_status_led_stale_wins);
  RUN_TEST(test_status_led_thermal_colors);
  RUN_TEST(test_status_led_boot_white);
  RUN_TEST(test_status_led_activity_flash);
  RUN_TEST(test_status_led_dashboard_idle);
  RUN_TEST(test_status_led_wifi_states);
  return UNITY_END();
}
