// Host suite for the application composition root (src/app/app.cpp).
//
// The suite compiles the real app.cpp into this TU. Its own quoted includes
// resolve the host shadows first (-Itest/mocks precedes -Isrc), so the
// queues, tasks, watchdog, WiFi, web, UART and logger surfaces are captured
// stand-ins while the composition code itself is the firmware's own. The
// captured task entry points are run directly: after a configured number of
// delay calls the mock scheduler throws MockTaskYield to unwind the task's
// for(;;) loop back here — a single-threaded stand-in for preemption.
//
// What this suite deliberately does NOT claim: HTTP/SSE behavior (web
// shadow just records begin), UART byte/framing behavior (service shadow
// captures the line handler), WiFi state-machine behavior (own suite,
// test_wifi_fallback). The point here is the flow: commands reach the
// controller, snapshots reach the readers, the stale herald fires once,
// settings revisions reach WiFi, the restart guard creates one task.
#include <unity.h>

#include <cstring>

#include <new>

#include "Adafruit_NeoPixel.h"
#include "Arduino.h"
#include "esp_task_wdt.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "platform/adc_sensor.h"
#include "platform/heater_pwm.h"
#include "platform/logger.h"
#include "platform/wifi_service.h"

// The composition root under test. Defines App gApp for this binary only.
#include "../../../src/app/app.cpp"

namespace {

uint32_t countLog(LogLevel level, const char *needle) {
  uint32_t hits = 0;
  for (const MockLogEntry &entry : g_mockLog) {
    if (entry.level == level && std::strstr(entry.text.c_str(), needle)) {
      ++hits;
    }
  }
  return hits;
}

// Run a captured task entry point for `iterations` delay periods, then
// unwind its for(;;) loop with the mock scheduler's yield.
void runTask(size_t index, uint32_t iterations) {
  TEST_ASSERT_GREATER_OR_EQUAL_UINT32(static_cast<uint32_t>(index) + 1,
                                      g_mockTaskDefs.size());
  g_mockTaskDelays = 0;
  g_mockTaskDelayLimit = iterations;
  try {
    g_mockTaskDefs.at(index).fn(g_mockTaskDefs.at(index).arg);
  } catch (const MockTaskYield &) {
  }
  g_mockTaskDelayLimit = 0;
}

bool runLine(const char *line, String &out) {
  TEST_ASSERT_TRUE(static_cast<bool>(g_mockUartHandler));
  return g_mockUartHandler(line, out);
}

void enqueueSetpoint(float celsius) {
  core::Command command{};
  command.type = core::Command::Type::SetSetpoint;
  command.value = celsius;
  TEST_ASSERT_TRUE(gApp.enqueueCommand(command));
}

void enqueueGains(float kp, float ki, float kd) {
  core::Command command{};
  command.type = core::Command::Type::SetGains;
  command.gains = core::PidGains{kp, ki, kd};
  TEST_ASSERT_TRUE(gApp.enqueueCommand(command));
}

void enqueueMode(core::Mode mode) {
  core::Command command{};
  command.type = core::Command::Type::SetMode;
  command.mode = mode;
  TEST_ASSERT_TRUE(gApp.enqueueCommand(command));
}

}  // namespace

void setUp() {
  g_mockMicros = 0;
  g_mockMillis = 0;
  g_mockFreeHeap = 180000;
  g_mockMinFreeHeap = 150000;
  g_mockMaxAllocHeap = 170000;
  g_mockCommands.clear();
  g_mockQueueFull = false;
  g_mockStateReady = false;
  g_mockTaskDefs.clear();
  g_mockTaskDelayLimit = 0;
  g_mockTaskDelays = 0;
  g_mockLog.clear();
  g_mockWifiState = core::WifiState::Connected;
  g_mockWifiRssi = -54;
  g_mockWifiIp = "192.168.1.50";
  g_mockWifiHostname = "fruitsnack";
  g_mockWifiSsid = "benchnet";
  g_mockReconnectRequests = 0;
  g_mockWifiBegins = 0;
  g_mockWifiLoops = 0;
  g_mockWifiApplyCalls = 0;
  g_mockWifiAppliedHostname.clear();
  g_mockWebBegins = 0;
  g_mockSerialBegins = 0;
  g_mockWdtAdds = 0;
  g_mockWdtFeeds = 0;
  g_mockRestarts = 0;
  g_mockAdc = FakeAdc{985.0f, 1222};  // healthy divider, ~150 C
  g_mockHeater = FakeHeaterPwm{};
  fakeNeoPixel = FakeNeoPixel{};

  // Pristine composition root over the global placement.
  gApp.~App();
  ::new (&gApp) App();
}

void tearDown() {}

static void test_begin_binds_both_tasks() {
  gApp.begin();

  TEST_ASSERT_EQUAL_UINT32(2, g_mockTaskDefs.size());
  TEST_ASSERT_EQUAL_STRING("control", g_mockTaskDefs[0].name.c_str());
  TEST_ASSERT_EQUAL_UINT32(3, g_mockTaskDefs[0].prio);
  TEST_ASSERT_EQUAL_INT8(1, g_mockTaskDefs[0].core);
  TEST_ASSERT_EQUAL_STRING("io", g_mockTaskDefs[1].name.c_str());
  TEST_ASSERT_EQUAL_UINT32(2, g_mockTaskDefs[1].prio);
  TEST_ASSERT_EQUAL_INT8(0, g_mockTaskDefs[1].core);

  TEST_ASSERT_EQUAL_UINT32(2, g_mockSerialBegins);  // Serial + Serial1
  TEST_ASSERT_EQUAL_UINT32(1, g_mockWebBegins);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockWifiBegins);
  TEST_ASSERT_EQUAL_UINT32(1, countLog(LogLevel::Info, "WS2812"));
  TEST_ASSERT_EQUAL_UINT32(1, countLog(LogLevel::Info, "ready"));
  TEST_ASSERT_EQUAL_UINT32(0, countLog(LogLevel::Error, "fatal"));
}

static void test_control_flow_applies_commands() {
  gApp.begin();
  g_mockMicros = 200000;  // open QuickPID's first-compute time gate
  enqueueMode(core::Mode::Pid);
  enqueueGains(8.0f, 0.2f, 40.0f);
  enqueueSetpoint(210.0f);

  runTask(0, 1);  // drain all three, update once, publish the snapshot

  const core::State state = gApp.snapshot();
  TEST_ASSERT_EQUAL_UINT32(1, state.seq);
  TEST_ASSERT_EQUAL_FLOAT(210.0f, state.setpointC);
  TEST_ASSERT_GREATER_THAN_FLOAT(99.0f, state.outputPct);
  TEST_ASSERT_TRUE(state.heaterOn);
  TEST_ASSERT_EQUAL_UINT32(255, state.duty);
}

static void test_factory_gains_drive_nothing() {
  gApp.begin();
  enqueueSetpoint(210.0f);

  runTask(0, 1);

  // Factory gains are 0/0/0: a fresh device accepts a setpoint but heats
  // nothing until it is tuned.
  const core::State state = gApp.snapshot();
  TEST_ASSERT_EQUAL_FLOAT(210.0f, state.setpointC);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, state.outputPct);
  TEST_ASSERT_FALSE(state.heaterOn);
  TEST_ASSERT_EQUAL_UINT32(0, state.duty);
}

static void test_snapshot_reports_diagnostics() {
  gApp.begin();
  runTask(0, 1);

  const core::State state = gApp.snapshot();
  TEST_ASSERT_EQUAL_UINT32(180000, state.diagnostics.freeHeap);
  TEST_ASSERT_EQUAL_UINT32(150000, state.diagnostics.minFreeHeap);
  // 100 - 170000*100/180000 = 6 percent fragmented.
  TEST_ASSERT_EQUAL_UINT32(6, state.diagnostics.heapFragmentation);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connected,
                        (int)state.diagnostics.wifiState);
  TEST_ASSERT_EQUAL_INT32(-54, state.diagnostics.wifiRssi);
  TEST_ASSERT_EQUAL_STRING("192.168.1.50", state.diagnostics.ipAddress);
  TEST_ASSERT_EQUAL_STRING("fruitsnack", state.diagnostics.hostname);
  TEST_ASSERT_TRUE(state.uptimeMs > 0);
}

static void test_io_stale_herald_warns_once() {
  gApp.begin();

  // The control task never runs: after a second of io ticks the snapshot
  // is stale and the rising edge is logged exactly once.
  runTask(1, 110);

  TEST_ASSERT_EQUAL_UINT32(1, countLog(LogLevel::Warn, "control: snapshot stalled"));
  TEST_ASSERT_EQUAL_UINT32(1, g_mockWdtAdds);   // io subscribed
  TEST_ASSERT_EQUAL_UINT32(110, g_mockWdtFeeds);
}

static void test_stale_rearms_after_recovery() {
  gApp.begin();

  runTask(1, 110);  // episode one: stale at t~1060
  TEST_ASSERT_EQUAL_UINT32(1, countLog(LogLevel::Warn, "control: snapshot stalled"));

  runTask(0, 1);  // control publishes a fresh snapshot
  runTask(1, 3);  // io observes the new seq; the edge re-arms

  runTask(1, 105);  // episode two: stale again
  TEST_ASSERT_EQUAL_UINT32(2, countLog(LogLevel::Warn, "control: snapshot stalled"));
}

static void test_boot_led_then_idle_cyan() {
  gApp.begin();

  runTask(1, 5);  // first LED write at t=90, inside the boot window
  TEST_ASSERT_EQUAL_UINT8(255, fakeNeoPixel.r);
  TEST_ASSERT_EQUAL_UINT8(255, fakeNeoPixel.g);
  TEST_ASSERT_EQUAL_UINT8(255, fakeNeoPixel.b);

  // Far past the 600 ms boot window, wifi connected: the idle cyan breath.
  runTask(1, 62);
  TEST_ASSERT_EQUAL_UINT8(0, fakeNeoPixel.r);
  TEST_ASSERT_EQUAL_UINT8(83, fakeNeoPixel.g);
  TEST_ASSERT_EQUAL_UINT8(113, fakeNeoPixel.b);
}

static void test_settings_revision_reaches_wifi() {
  gApp.begin();

  String out;
  TEST_ASSERT_TRUE(runLine("config set hostname newbench", out));
  TEST_ASSERT_EQUAL_STRING("config updated", out.c_str());

  runTask(1, 1);  // io notices the revision and hands the block to WiFi

  TEST_ASSERT_EQUAL_UINT32(1, g_mockWifiApplyCalls);
  TEST_ASSERT_EQUAL_STRING("newbench", g_mockWifiAppliedHostname.c_str());
}

static void test_begin_defaults_cause_no_spurious_apply() {
  gApp.begin();

  // begin()'s own settings update must not look like a change to io.
  runTask(1, 1);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockWifiApplyCalls);

  String out;
  TEST_ASSERT_TRUE(runLine("config", out));
  TEST_ASSERT_TRUE(std::strstr(out.c_str(), "hostname=fruitsnack") != nullptr);
}

static void test_reboot_guard_creates_one_task() {
  gApp.begin();

  String out;
  TEST_ASSERT_TRUE(runLine("reboot", out));
  TEST_ASSERT_EQUAL_STRING("rebooting", out.c_str());
  TEST_ASSERT_EQUAL_UINT32(3, g_mockTaskDefs.size());  // control, io, reboot
  TEST_ASSERT_EQUAL_UINT32(0, g_mockRestarts);

  // The captured reboot task runs on the host: delay, restart, delete.
  g_mockTaskDefs[2].fn(nullptr);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockRestarts);

  // The guard: a second request reports success but spawns nothing.
  TEST_ASSERT_TRUE(runLine("reboot", out));
  TEST_ASSERT_EQUAL_UINT32(3, g_mockTaskDefs.size());
  TEST_ASSERT_EQUAL_UINT32(1, g_mockRestarts);
}

static void test_uart_handler_wires_router() {
  gApp.begin();

  String out;
  TEST_ASSERT_TRUE(runLine("status", out));
  TEST_ASSERT_TRUE(std::strstr(out.c_str(), "mode=off") != nullptr);

  TEST_ASSERT_FALSE(runLine("nonsense xyz", out));
  TEST_ASSERT_TRUE(std::strstr(out.c_str(), "unknown command") != nullptr);
}

static void test_wdt_subscribe_and_feed() {
  gApp.begin();

  runTask(0, 3);
  runTask(1, 5);

  TEST_ASSERT_EQUAL_UINT32(2, g_mockWdtAdds);
  TEST_ASSERT_EQUAL_UINT32(8, g_mockWdtFeeds);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_begin_binds_both_tasks);
  RUN_TEST(test_control_flow_applies_commands);
  RUN_TEST(test_factory_gains_drive_nothing);
  RUN_TEST(test_snapshot_reports_diagnostics);
  RUN_TEST(test_io_stale_herald_warns_once);
  RUN_TEST(test_stale_rearms_after_recovery);
  RUN_TEST(test_boot_led_then_idle_cyan);
  RUN_TEST(test_settings_revision_reaches_wifi);
  RUN_TEST(test_begin_defaults_cause_no_spurious_apply);
  RUN_TEST(test_reboot_guard_creates_one_task);
  RUN_TEST(test_uart_handler_wires_router);
  RUN_TEST(test_wdt_subscribe_and_feed);
  return UNITY_END();
}
