// Console router vocabulary, reply formats and side effects, pinned
// end-to-end on the host. The queue, WiFi service and settings store are
// dumb doubles; everything between them and the replies is the router's
// own code — the same code the UART console and the web console run.
#include <unity.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "app/command_router.h"
#include "config/config.h"
#include "core/command.h"
#include "core/settings.h"
#include "core/text.h"

namespace {

core::State g_state;
core::Sample g_samples[3];
size_t g_telemetryCount = 0;
size_t g_telemetryMax = 0;
bool g_restartOk = false;
uint32_t g_restartCalls = 0;

CommandRouter g_router;
SettingsStore g_store;
WifiService g_wifi;

void seedStore() {
  core::Settings settings = core::defaultSettings();
  settings.setpointC = 200.0f;
  settings.maxTemperatureC = 250.0f;
  settings.outputLimitPct = 100.0f;
  settings.gains = core::PidGains{8.0f, 0.2f, 40.0f};
  core::copyText(settings.wifiSsid, sizeof(settings.wifiSsid), "benchnet");
  g_store.current_ = settings;
  g_store.revision_ = 1;
  g_store.dirty_ = false;
  g_store.saveNowShouldFail = false;
  g_store.updateCalls = 0;
  g_store.saveNowCalls = 0;
}

void seedState() {
  g_state = core::State{};
  g_state.mode = core::Mode::Pid;
  g_state.phase = core::Phase::AtSetpoint;
  g_state.fault = core::FaultReason::None;
  g_state.setpointC = 200.0f;
  g_state.temperatureC = 150.5f;
  g_state.temperatureRawC = 149.8f;
  g_state.outputPct = 42.5f;
  g_state.heaterOn = true;
  g_state.pwmReady = true;
  g_state.maxTemperatureC = 250.0f;
  g_state.loopHz = 20.0f;
  g_state.uptimeMs = 123456;
  g_state.gains = core::PidGains{8.0f, 0.2f, 40.0f};
  g_state.sensor.status = core::SensorStatus::Ok;
  g_state.sensor.valid = true;
  g_state.sensor.adcMillivolts = 985.0f;
  g_state.sensor.adcRaw = 1222;
  g_state.sensor.resistanceOhms = 2000.0f;
  g_state.diagnostics.wifiState = core::WifiState::Connected;
  g_state.diagnostics.wifiRssi = -54;
  g_state.diagnostics.freeHeap = 180000;
  g_state.diagnostics.minFreeHeap = 150000;
  core::copyText(g_state.diagnostics.ipAddress,
                 sizeof(g_state.diagnostics.ipAddress), "192.168.1.50");
  core::copyText(g_state.diagnostics.hostname,
                 sizeof(g_state.diagnostics.hostname), "fruitsnack");
}

}  // namespace

void setUp() {
  seedState();
  seedStore();
  g_samples[0] = core::Sample{1000, 150.5f, 200.0f, 42.5f};
  g_samples[1] = core::Sample{2000, 151.0f, 200.0f, 50.0f};
  g_telemetryCount = 0;
  g_telemetryMax = 0;
  g_restartOk = false;
  g_restartCalls = 0;
  g_mockCommands.clear();
  g_mockQueueFull = false;
  g_mockReconnectRequests = 0;
  g_mockWifiSsid = "livessid";
  g_mockWifiState = core::WifiState::Connected;
  g_mockWifiRssi = -54;
  g_mockWifiIp = "192.168.1.50";
  g_mockWifiHostname = "fruitsnack";

  g_router.begin(
      g_store, g_wifi, reinterpret_cast<QueueHandle_t>(1),
      [] { return g_state; },
      [](core::Sample *out, size_t max) {
        g_telemetryMax = max;
        const size_t n = g_telemetryCount < max ? g_telemetryCount : max;
        for (size_t i = 0; i < n; ++i) out[i] = g_samples[i];
        return n;
      },
      [] {
        ++g_restartCalls;
        return g_restartOk;
      });
}

void tearDown() {}

// --- dispatch ---------------------------------------------------------------

static void assertReply(const char *line, bool ok, const char *text) {
  const CommandReply reply = g_router.execute(line);
  TEST_ASSERT_EQUAL_INT(ok ? 1 : 0, reply.ok ? 1 : 0);
  if (text != nullptr) TEST_ASSERT_EQUAL_STRING(text, reply.text.c_str());
}

static void test_help_lists_every_command() {
  const CommandReply reply = g_router.execute("help");
  TEST_ASSERT_TRUE(reply.ok);
  TEST_ASSERT_EQUAL_STRING(
      "commands:\n"
      "  help                       show this list\n"
      "  status                     live state summary\n"
      "  set <c> | sp <c>           set setpoint\n"
      "  mode off|pid|manual        select control mode\n"
      "  manual <pct> | duty <pct>  open-loop duty\n"
      "  pid [kp ki kd]             show or apply PID gains\n"
      "  config                     show persisted settings\n"
      "  config set <key> <value>   update a setting\n"
      "  sensor                     ADC and NTC diagnostics\n"
      "  graph [n]                  recent telemetry CSV\n"
      "  clear                      clear telemetry history\n"
      "  save                       persist settings and active gains\n"
      "  wifi status|set|clear|reconnect\n"
      "  info                       firmware and network info\n"
      "  reboot                     restart the controller",
      reply.text.c_str());
}

static void test_dispatch_is_case_insensitive() {
  const CommandReply lowered = g_router.execute("status");
  const CommandReply upper = g_router.execute("STATUS");
  TEST_ASSERT_TRUE(upper.ok);
  TEST_ASSERT_EQUAL_STRING(lowered.text.c_str(), upper.text.c_str());

  assertReply("MoDe PID", true, "mode = pid");
}

static void test_aliases_share_replies() {
  const CommandReply set = g_router.execute("set 180");
  const CommandReply sp = g_router.execute("sp 180");
  TEST_ASSERT_EQUAL_STRING(set.text.c_str(), sp.text.c_str());
  TEST_ASSERT_EQUAL_INT(core::Command::Type::SetSetpoint,
                        g_mockCommands.back().type);

  const CommandReply manual = g_router.execute("manual 62");
  const CommandReply duty = g_router.execute("duty 62");
  TEST_ASSERT_EQUAL_STRING(manual.text.c_str(), duty.text.c_str());
  TEST_ASSERT_EQUAL_INT(core::Command::Type::SetManualDuty,
                        g_mockCommands.back().type);
}

static void test_unknown_command() {
  assertReply("bogus", false, "unknown command; try 'help'");
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());
}

static void test_empty_and_whitespace_line_is_silent_success() {
  CommandReply reply = g_router.execute("");
  TEST_ASSERT_TRUE(reply.ok);
  TEST_ASSERT_TRUE(reply.text.isEmpty());

  reply = g_router.execute("   ");
  TEST_ASSERT_TRUE(reply.ok);
  TEST_ASSERT_TRUE(reply.text.isEmpty());
}

static void test_quoted_arguments_and_extra_whitespace() {
  assertReply("set   \"180\"", true, "setpoint = 180.00 C");
  assertReply("set 180 junk", true, "setpoint = 180.00 C");

  g_router.execute("wifi set \"my net\" \"pass word\"");
  const core::Settings settings = g_store.current();
  TEST_ASSERT_EQUAL_STRING("my net", settings.wifiSsid);
  TEST_ASSERT_EQUAL_STRING("pass word", settings.wifiPassword);
}

// --- set --------------------------------------------------------------------

static void test_set_replies_clamps_and_persists() {
  assertReply("set 180", true, "setpoint = 180.00 C");
  TEST_ASSERT_EQUAL_INT(core::Command::Type::SetSetpoint,
                        g_mockCommands.back().type);
  TEST_ASSERT_EQUAL_FLOAT(180.0f, g_mockCommands.back().value);
  TEST_ASSERT_EQUAL_FLOAT(180.0f, g_store.current().setpointC);
  TEST_ASSERT_EQUAL_UINT32(1, g_store.updateCalls);

  assertReply("set 180.5", true, "setpoint = 180.50 C");

  // The live max temperature bounds the clamp; the store write follows.
  assertReply("set 999", true, "setpoint = 250.00 C");
  TEST_ASSERT_EQUAL_FLOAT(250.0f, g_mockCommands.back().value);
  assertReply("set -50", true, "setpoint = 0.00 C");
  TEST_ASSERT_EQUAL_FLOAT(0.0f, g_mockCommands.back().value);
}

static void test_set_rejects_bad_input() {
  assertReply("set", false, "usage: set <celsius>");
  assertReply("set abc", false, "invalid temperature");
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
}

// --- mode -------------------------------------------------------------------

static void test_mode_selects_and_replies() {
  assertReply("mode off", true, "mode = off");
  TEST_ASSERT_EQUAL_INT(core::Mode::Off, g_mockCommands.back().mode);
  assertReply("mode pid", true, "mode = pid");
  TEST_ASSERT_EQUAL_INT(core::Mode::Pid, g_mockCommands.back().mode);
  assertReply("mode manual", true, "mode = manual");
  TEST_ASSERT_EQUAL_INT(core::Mode::Manual, g_mockCommands.back().mode);
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
}

static void test_mode_rejections() {
  assertReply("mode", false, "usage: mode off|pid|manual");
  assertReply("mode turbo", false, "unknown mode");

  g_state.fault = core::FaultReason::Runaway;
  assertReply("mode pid", false, "mode refused: runaway");
  assertReply("mode manual", false, "mode refused: runaway");
  assertReply("mode off", true, "mode = off");

  g_state.fault = core::FaultReason::None;
  g_state.pwmReady = false;
  assertReply("mode pid", false, "mode refused: pwm output is not ready");
  assertReply("mode off", true, "mode = off");
  TEST_ASSERT_EQUAL_size_t(2, g_mockCommands.size());
}

// --- manual -----------------------------------------------------------------

static void test_manual_replies_and_clamps() {
  assertReply("manual 55.5", true, "manual duty = 55.5 %");
  TEST_ASSERT_EQUAL_INT(core::Command::Type::SetManualDuty,
                        g_mockCommands.back().type);
  TEST_ASSERT_EQUAL_FLOAT(55.5f, g_mockCommands.back().value);

  assertReply("duty 62", true, "manual duty = 62.0 %");
  assertReply("manual -5", true, "manual duty = 0.0 %");
  TEST_ASSERT_EQUAL_FLOAT(0.0f, g_mockCommands.back().value);
  assertReply("manual 150", true, "manual duty = 100.0 %");
  TEST_ASSERT_EQUAL_FLOAT(100.0f, g_mockCommands.back().value);
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
}

static void test_manual_rejections() {
  assertReply("manual", false, "usage: manual <0..100>");
  assertReply("manual abc", false, "invalid duty");
}

// --- pid --------------------------------------------------------------------

static void test_pid_shows_stored_not_live_gains() {
  g_state.gains = core::PidGains{9.0f, 0.3f, 41.0f};
  assertReply("pid", true, "kp=8.0000 ki=0.2000 kd=40.0000");
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
}

static void test_pid_applies_live_without_persisting() {
  assertReply("pid 9 0.3 41", true, "pid gains applied (not saved)");
  TEST_ASSERT_EQUAL_INT(core::Command::Type::SetGains,
                        g_mockCommands.back().type);
  TEST_ASSERT_EQUAL_FLOAT(9.0f, g_mockCommands.back().gains.kp);
  TEST_ASSERT_EQUAL_FLOAT(0.3f, g_mockCommands.back().gains.ki);
  TEST_ASSERT_EQUAL_FLOAT(41.0f, g_mockCommands.back().gains.kd);
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
  TEST_ASSERT_EQUAL_FLOAT(8.0f, g_store.current().gains.kp);
}

static void test_pid_rejections_and_sanitize_clamp() {
  assertReply("pid 9 0.3", false, "usage: pid <kp> <ki> <kd>");
  assertReply("pid -1 0.3 41", false, "invalid gains");
  assertReply("pid 9 abc 41", false, "invalid gains");
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());

  assertReply("pid 10001 0 0", true, "pid gains applied (not saved)");
  TEST_ASSERT_EQUAL_FLOAT(10000.0f, g_mockCommands.back().gains.kp);
}

// --- config -----------------------------------------------------------------

static void test_config_dump() {
  assertReply(
      "config", true,
      "hostname=fruitsnack wifiSsid=benchnet setpoint=200.00 max=250.00 "
      "limit=100.0\noffset=0.00 pullup=4700 kp=8.0000 ki=0.2000 kd=40.0000");
}

static void test_config_set_updates_store_and_applies_live() {
  g_state.gains = core::PidGains{9.0f, 0.3f, 41.0f};

  assertReply("config set setpoint 190", true, "config updated");
  TEST_ASSERT_EQUAL_FLOAT(190.0f, g_store.current().setpointC);
  TEST_ASSERT_EQUAL_UINT32(1, g_store.updateCalls);
  const core::Command &command = g_mockCommands.back();
  TEST_ASSERT_EQUAL_INT(core::Command::Type::ApplySettings, command.type);
  TEST_ASSERT_EQUAL_FLOAT(190.0f, command.settings.setpointC);

  // Live gains ride along on every config write; the store keeps the saved
  // ones until `save`.
  assertReply("config set max 260", true, "config updated");
  TEST_ASSERT_EQUAL_FLOAT(9.0f, g_mockCommands.back().settings.gains.kp);
  TEST_ASSERT_EQUAL_FLOAT(0.3f, g_mockCommands.back().settings.gains.ki);
  TEST_ASSERT_EQUAL_FLOAT(41.0f, g_mockCommands.back().settings.gains.kd);
  TEST_ASSERT_EQUAL_FLOAT(8.0f, g_store.current().gains.kp);

  assertReply("config set hostname bench", true, "config updated");
  TEST_ASSERT_EQUAL_STRING("bench", g_store.current().hostname);

  // Numbers pass through sanitize: setpoint never exceeds the live max.
  // (The max was raised to 260 earlier in this test, so that is the bound.)
  assertReply("config set setpoint 999", true, "config updated");
  TEST_ASSERT_EQUAL_FLOAT(260.0f, g_store.current().setpointC);
}

static void test_config_gain_door_and_rejections() {
  assertReply("config set kp 5", false,
              "use 'pid <kp> <ki> <kd>' and 'save' to change gains");
  assertReply("config set ki 5", false,
              "use 'pid <kp> <ki> <kd>' and 'save' to change gains");
  assertReply("config set kd 5", false,
              "use 'pid <kp> <ki> <kd>' and 'save' to change gains");
  assertReply("config set bogus 5", false, "unknown config key");
  assertReply("config set max abc", false, "invalid number");
  assertReply("config set", false, "usage: config set <key> <value>");
  assertReply("config bogus", false, "usage: config set <key> <value>");
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
}

// --- save -------------------------------------------------------------------

static void test_save_persists_live_gains() {
  g_state.gains = core::PidGains{9.0f, 0.3f, 41.0f};
  assertReply("save", true, "settings saved");
  TEST_ASSERT_EQUAL_UINT32(1, g_store.updateCalls);
  TEST_ASSERT_EQUAL_UINT32(1, g_store.saveNowCalls);
  TEST_ASSERT_EQUAL_FLOAT(9.0f, g_store.current().gains.kp);
  TEST_ASSERT_EQUAL_FLOAT(0.3f, g_store.current().gains.ki);
  TEST_ASSERT_EQUAL_FLOAT(41.0f, g_store.current().gains.kd);
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());
}

static void test_save_failure() {
  g_store.saveNowShouldFail = true;
  assertReply("save", false, "settings save failed");
}

// --- wifi -------------------------------------------------------------------

static void test_wifi_status_default() {
  const char *expected =
      "state=connected ip=192.168.1.50 host=fruitsnack ssid=livessid rssi=-54";
  assertReply("wifi", true, expected);
  assertReply("wifi status", true, expected);
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
}

static void test_wifi_set_and_clear() {
  assertReply("wifi set homenet secret123", true, "wifi credentials updated");
  core::Settings settings = g_store.current();
  TEST_ASSERT_EQUAL_STRING("homenet", settings.wifiSsid);
  TEST_ASSERT_EQUAL_STRING("secret123", settings.wifiPassword);

  assertReply("wifi set opennet", true, "wifi credentials updated");
  settings = g_store.current();
  TEST_ASSERT_EQUAL_STRING("opennet", settings.wifiSsid);
  TEST_ASSERT_EQUAL_STRING("", settings.wifiPassword);

  assertReply("wifi clear", true, "wifi credentials cleared; setup AP will start");
  settings = g_store.current();
  TEST_ASSERT_EQUAL_STRING("", settings.wifiSsid);
  TEST_ASSERT_EQUAL_STRING("", settings.wifiPassword);
}

static void test_wifi_reconnect_and_usage() {
  assertReply("wifi reconnect", true, "wifi reconnect requested");
  TEST_ASSERT_EQUAL_UINT32(1, g_mockReconnectRequests);

  assertReply("wifi bogus", false, "usage: wifi status|set|clear|reconnect");
  assertReply("wifi set", false, "usage: wifi set <ssid> [password]");
}

// --- status / sensor / info / graph / clear / reboot -------------------------

static void test_status_format() {
  assertReply(
      "status", true,
      "mode=pid phase=at-setpoint fault=none\n"
      "temp=150.50 C raw=149.80 C set=200.00 C\n"
      "output=42.5 % heater=on pwm=ready\n"
      "sensor=ok adc=985 mV counts=1222 resistance=2000 ohm\n"
      "loop=20 Hz wifi=connected ip=192.168.1.50 rssi=-54");
}

static void test_status_reflects_fault_and_pwm() {
  g_state.fault = core::FaultReason::Runaway;
  g_state.pwmReady = false;
  g_state.heaterOn = false;
  const CommandReply reply = g_router.execute("status");
  TEST_ASSERT_NOT_NULL(strstr(reply.text.c_str(), "fault=runaway"));
  TEST_ASSERT_NOT_NULL(strstr(reply.text.c_str(), "heater=off pwm=detached"));
}

static void test_sensor_format() {
  assertReply(
      "sensor", true,
      "status=ok temp=150.50 raw=149.80 adc=985 mV counts=1222 "
      "resistance=2000 ohm\nfault=none pwm=ready");

  g_state.pwmReady = false;
  const CommandReply reply = g_router.execute("sensor");
  TEST_ASSERT_NOT_NULL(strstr(reply.text.c_str(), "pwm=detached"));
}

static void test_info_format() {
  char banner[64];
  snprintf(banner, sizeof(banner), "%s %s\n", FW_NAME, FW_VERSION);
  const std::string text =
      std::string(banner) +
      "chip=ESP32-S3 heap=180000 min=150000 flash=8388608 psram=2097152\n"
      "uptime=123456 ms ip=192.168.1.50 host=fruitsnack wifi=connected "
      "rssi=-54";
  assertReply("info", true, text.c_str());
}

static void test_graph_csv_format() {
  g_telemetryCount = 2;
  assertReply("graph", true,
              "1000,150.50,200.00,42.5\n2000,151.00,200.00,50.0\n");
}

static void test_graph_limit_rules() {
  g_telemetryCount = 0;
  assertReply("graph", true, "no samples");

  g_router.execute("graph 5");
  TEST_ASSERT_EQUAL_size_t(5, g_telemetryMax);
  g_router.execute("graph abc");
  TEST_ASSERT_EQUAL_size_t(20, g_telemetryMax);
  g_router.execute("graph 999");
  TEST_ASSERT_EQUAL_size_t(60, g_telemetryMax);
}

static void test_clear_enqueues_command() {
  assertReply("clear", true, "telemetry cleared");
  TEST_ASSERT_EQUAL_INT(core::Command::Type::ClearTelemetry,
                        g_mockCommands.back().type);
}

static void test_reboot_calls_handler() {
  g_restartOk = true;
  assertReply("reboot", true, "rebooting");
  TEST_ASSERT_EQUAL_UINT32(1, g_restartCalls);
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());

  g_restartOk = false;
  assertReply("reboot", false, "reboot failed");
  TEST_ASSERT_EQUAL_UINT32(2, g_restartCalls);
}

// --- cross-cutting invariants -----------------------------------------------

static void test_read_only_commands_touch_nothing() {
  const uint32_t revision = g_store.revision_;
  g_router.execute("help");
  g_router.execute("status");
  g_router.execute("sensor");
  g_router.execute("info");
  g_telemetryCount = 1;
  g_router.execute("graph");
  g_router.execute("wifi status");
  g_router.execute("pid");
  g_router.execute("config");
  TEST_ASSERT_EQUAL_UINT32(revision, g_store.revision_);
  TEST_ASSERT_EQUAL_UINT32(0, g_store.saveNowCalls);
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());
}

static void test_queue_full_fails_without_side_effects() {
  g_mockQueueFull = true;
  assertReply("set 180", false, "command queue full");
  assertReply("mode pid", false, "command queue full");
  assertReply("manual 50", false, "command queue full");
  assertReply("pid 9 0.3 41", false, "command queue full");
  assertReply("config set max 260", false, "command queue full");
  assertReply("clear", false, "command queue full");
  TEST_ASSERT_EQUAL_size_t(0, g_mockCommands.size());
  // Nothing was applied and nothing was persisted while the queue refused.
  TEST_ASSERT_EQUAL_UINT32(0, g_store.updateCalls);
  TEST_ASSERT_EQUAL_FLOAT(250.0f, g_store.current().maxTemperatureC);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_help_lists_every_command);
  RUN_TEST(test_dispatch_is_case_insensitive);
  RUN_TEST(test_aliases_share_replies);
  RUN_TEST(test_unknown_command);
  RUN_TEST(test_empty_and_whitespace_line_is_silent_success);
  RUN_TEST(test_quoted_arguments_and_extra_whitespace);
  RUN_TEST(test_set_replies_clamps_and_persists);
  RUN_TEST(test_set_rejects_bad_input);
  RUN_TEST(test_mode_selects_and_replies);
  RUN_TEST(test_mode_rejections);
  RUN_TEST(test_manual_replies_and_clamps);
  RUN_TEST(test_manual_rejections);
  RUN_TEST(test_pid_shows_stored_not_live_gains);
  RUN_TEST(test_pid_applies_live_without_persisting);
  RUN_TEST(test_pid_rejections_and_sanitize_clamp);
  RUN_TEST(test_config_dump);
  RUN_TEST(test_config_set_updates_store_and_applies_live);
  RUN_TEST(test_config_gain_door_and_rejections);
  RUN_TEST(test_save_persists_live_gains);
  RUN_TEST(test_save_failure);
  RUN_TEST(test_wifi_status_default);
  RUN_TEST(test_wifi_set_and_clear);
  RUN_TEST(test_wifi_reconnect_and_usage);
  RUN_TEST(test_status_format);
  RUN_TEST(test_status_reflects_fault_and_pwm);
  RUN_TEST(test_sensor_format);
  RUN_TEST(test_info_format);
  RUN_TEST(test_graph_csv_format);
  RUN_TEST(test_graph_limit_rules);
  RUN_TEST(test_clear_enqueues_command);
  RUN_TEST(test_reboot_calls_handler);
  RUN_TEST(test_read_only_commands_touch_nothing);
  RUN_TEST(test_queue_full_fails_without_side_effects);
  return UNITY_END();
}
