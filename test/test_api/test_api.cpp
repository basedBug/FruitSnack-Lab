// JSON contract suite for src/net/api.cpp. These tests pin the wire shapes
// the dashboard consumes: the grouped state/config documents, the system
// diagnostics formula, and the config-patch parser with its exact error
// vocabulary. The WifiService and ESP heap globals are test doubles; the
// serialization code under test is the firmware's own.
#include <ArduinoJson.h>
#include <unity.h>

#include <cmath>
#include <cstring>

#include "core/settings.h"
#include "core/text.h"
#include "net/api.h"

void setUp() {}
void tearDown() {}

namespace {

core::Settings benchConfig() {
  core::Settings settings = core::defaultSettings();
  settings.setpointC = 200.0f;
  settings.maxTemperatureC = 250.0f;
  settings.outputLimitPct = 100.0f;
  settings.sensorOffsetC = 0.0f;
  settings.ntcPullupOhms = 4700.0f;
  settings.gains = core::PidGains{8.0f, 0.2f, 40.0f};
  return settings;
}

core::State benchState() {
  core::State state{};
  state.seq = 42;
  state.uptimeMs = 1234;
  state.mode = core::Mode::Pid;
  state.phase = core::Phase::Heating;
  state.fault = core::FaultReason::None;
  state.setpointC = 200.0f;
  state.temperatureC = 187.5f;
  state.temperatureRawC = 186.25f;
  state.outputPct = 73.2f;
  state.duty = 187.0f;  // UART-only: must not appear in the JSON.
  state.heaterOn = true;
  state.pwmReady = true;
  state.maxTemperatureC = 250.0f;
  state.loopHz = 20;
  state.gains = core::PidGains{8.0f, 0.2f, 40.0f};
  state.terms = core::PidTerms{586.4f, 14.6f, -12.3f, false};
  state.sensor.status = core::SensorStatus::Ok;
  state.sensor.valid = true;
  state.sensor.temperatureC = 187.5f;
  state.sensor.adcMillivolts = 985.0f;
  state.sensor.adcRaw = 1222;
  state.sensor.resistanceOhms = 2506.0f;
  state.diagnostics.freeHeap = 180000;
  state.diagnostics.minFreeHeap = 150000;
  state.diagnostics.heapFragmentation = 6;
  state.diagnostics.wifiState = core::WifiState::Connected;
  state.diagnostics.wifiRssi = -54;
  core::copyText(state.diagnostics.ipAddress, sizeof(state.diagnostics.ipAddress),
                 "192.168.1.8");
  core::copyText(state.diagnostics.hostname, sizeof(state.diagnostics.hostname),
                 "fruitsnack");
  return state;
}

bool parse(const char *text, JsonDocument &doc) {
  return deserializeJson(doc, text) == DeserializationError::Ok;
}

}  // namespace

static void test_state_json_pins_every_key() {
  JsonDocument doc;
  api::stateToJson(doc, benchState());

  TEST_ASSERT_EQUAL_UINT32(42, doc["seq"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(1234, doc["uptime"].as<uint32_t>());

  TEST_ASSERT_EQUAL_STRING("pid", doc["control"]["mode"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("heating", doc["control"]["phase"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("none", doc["control"]["fault"].as<const char *>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, doc["control"]["setpoint"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 73.2f, doc["control"]["output"].as<float>());
  TEST_ASSERT_TRUE(doc["control"]["heaterOn"].as<bool>());
  TEST_ASSERT_TRUE(doc["control"]["pwmReady"].as<bool>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 250.0f,
                           doc["control"]["maxTemperature"].as<float>());
  TEST_ASSERT_EQUAL_INT(20, doc["control"]["loopHz"].as<int>());

  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.0f, doc["pid"]["gains"]["kp"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2f, doc["pid"]["gains"]["ki"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, doc["pid"]["gains"]["kd"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 586.4f, doc["pid"]["terms"]["p"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 14.6f, doc["pid"]["terms"]["i"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -12.3f, doc["pid"]["terms"]["d"].as<float>());
  TEST_ASSERT_FALSE(doc["pid"]["terms"]["saturated"].as<bool>());

  TEST_ASSERT_EQUAL_STRING("ok", doc["sensor"]["status"].as<const char *>());
  TEST_ASSERT_TRUE(doc["sensor"]["valid"].as<bool>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 187.5f, doc["sensor"]["temperature"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 186.25f,
                           doc["sensor"]["temperatureRaw"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 985.0f, doc["sensor"]["adcMv"].as<float>());
  TEST_ASSERT_EQUAL_UINT32(1222, doc["sensor"]["adcCounts"].as<uint32_t>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 2506.0f, doc["sensor"]["resistance"].as<float>());

  TEST_ASSERT_EQUAL_INT(180000, doc["system"]["freeHeap"].as<int>());
  TEST_ASSERT_EQUAL_INT(150000, doc["system"]["minFreeHeap"].as<int>());
  TEST_ASSERT_EQUAL_INT(6, doc["system"]["heapFragmentation"].as<int>());
  TEST_ASSERT_EQUAL_STRING("connected", doc["system"]["wifi"].as<const char *>());
  TEST_ASSERT_EQUAL_INT(-54, doc["system"]["rssi"].as<int>());
  TEST_ASSERT_EQUAL_STRING("192.168.1.8", doc["system"]["ip"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("fruitsnack", doc["system"]["hostname"].as<const char *>());

  // Contract regressions: values that left the top level must stay gone.
  TEST_ASSERT_TRUE(doc["duty"].isNull());
  TEST_ASSERT_TRUE(doc["temperature"].isNull());
  TEST_ASSERT_TRUE(doc["temperatureRaw"].isNull());
  TEST_ASSERT_TRUE(doc["kp"].isNull());
  TEST_ASSERT_TRUE(doc["setpoint"].isNull());
  TEST_ASSERT_TRUE(doc["mode"].isNull());
}

static void test_config_json_pins_every_key() {
  JsonDocument doc;
  api::configToJson(doc, benchConfig());

  TEST_ASSERT_EQUAL_STRING("fruitsnack", doc["hostname"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("", doc["wifi"]["ssid"].as<const char *>());
  TEST_ASSERT_FALSE(doc["wifi"]["configured"].as<bool>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, doc["control"]["setpoint"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 250.0f,
                           doc["control"]["maxTemperature"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, doc["control"]["outputLimit"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 8.0f, doc["pid"]["kp"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.2f, doc["pid"]["ki"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 40.0f, doc["pid"]["kd"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, doc["sensor"]["offset"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 4700.0f, doc["sensor"]["pullupOhms"].as<float>());

  // A stored network makes the flag flip without changing the shape.
  core::Settings withWifi = benchConfig();
  core::copyText(withWifi.wifiSsid, sizeof(withWifi.wifiSsid), "bench");
  api::configToJson(doc, withWifi);
  TEST_ASSERT_TRUE(doc["wifi"]["configured"].as<bool>());
}

static void test_fill_diagnostics_formula() {
  g_mockFreeHeap = 180000;
  g_mockMinFreeHeap = 150000;
  g_mockMaxAllocHeap = 170000;

  core::Diagnostics diagnostics{};
  WifiService wifi;
  api::fillDiagnostics(diagnostics, wifi);

  // ESP-IDF definition: 100 - maxAlloc*100/freeHeap, floored at zero.
  TEST_ASSERT_EQUAL_INT(180000, diagnostics.freeHeap);
  TEST_ASSERT_EQUAL_INT(150000, diagnostics.minFreeHeap);
  TEST_ASSERT_EQUAL_INT(6, diagnostics.heapFragmentation);

  // Fully fragmented: the largest block is the whole heap.
  g_mockMaxAllocHeap = 180000;
  api::fillDiagnostics(diagnostics, wifi);
  TEST_ASSERT_EQUAL_INT(0, diagnostics.heapFragmentation);

  // Degenerate heap: the field stays untouched rather than dividing by zero.
  g_mockFreeHeap = 0;
  diagnostics.heapFragmentation = 123;
  api::fillDiagnostics(diagnostics, wifi);
  TEST_ASSERT_EQUAL_INT(123, diagnostics.heapFragmentation);
}

static void test_fill_diagnostics_maps_wifi() {
  g_mockFreeHeap = 1;
  g_mockMinFreeHeap = 1;
  g_mockMaxAllocHeap = 1;
  g_mockWifiState = core::WifiState::Connected;
  g_mockWifiRssi = -47;
  g_mockWifiIp = "10.0.0.2";
  g_mockWifiHostname = "bench";

  core::Diagnostics diagnostics{};
  api::fillDiagnostics(diagnostics, WifiService());

  TEST_ASSERT_EQUAL(static_cast<int>(core::WifiState::Connected),
                    static_cast<int>(diagnostics.wifiState));
  TEST_ASSERT_EQUAL_INT(-47, diagnostics.wifiRssi);
  TEST_ASSERT_EQUAL_STRING("10.0.0.2", diagnostics.ipAddress);
  TEST_ASSERT_EQUAL_STRING("bench", diagnostics.hostname);
}

static void test_fill_diagnostics_truncates_copies() {
  g_mockFreeHeap = 1;
  g_mockMinFreeHeap = 1;
  g_mockMaxAllocHeap = 1;
  g_mockWifiIp = "1234567890123456789";
  g_mockWifiHostname = "abcdefghijabcdefghijabcdefghijabcdefghij";

  core::Diagnostics diagnostics{};
  api::fillDiagnostics(diagnostics, WifiService());

  TEST_ASSERT_EQUAL_INT(15, std::strlen(diagnostics.ipAddress));
  TEST_ASSERT_EQUAL_INT(31, std::strlen(diagnostics.hostname));
  TEST_ASSERT_EQUAL_UINT8('5', diagnostics.ipAddress[14]);
  TEST_ASSERT_EQUAL_UINT8('\0', diagnostics.ipAddress[15]);
  TEST_ASSERT_EQUAL_UINT8('a', diagnostics.hostname[30]);
  TEST_ASSERT_EQUAL_UINT8('\0', diagnostics.hostname[31]);
}

static void test_sample_json_marks_invalid_null() {
  core::Sample sample{};
  sample.tMs = 900;
  sample.temperatureC = 123.4f;
  sample.setpointC = 200.0f;
  sample.outputPct = 55.0f;

  JsonDocument doc;
  JsonArray array = doc["samples"].to<JsonArray>();
  api::sampleToJson(array, sample);
  TEST_ASSERT_EQUAL_UINT32(900, array[0]["t"].as<uint32_t>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 123.4f, array[0]["temp"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 200.0f, array[0]["sp"].as<float>());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 55.0f, array[0]["out"].as<float>());

  // An invalid reading travels as null, never as a fake zero.
  sample.temperatureC = std::nan("");
  doc.clear();
  array = doc["samples"].to<JsonArray>();
  api::sampleToJson(array, sample);
  TEST_ASSERT_TRUE(array[0]["temp"].isNull());
}

static void test_log_json_uses_level_names() {
  const LogLine line{5, 1000, LogLevel::Warn, "careful"};

  JsonDocument doc;
  JsonObject object = doc["logs"].to<JsonObject>();
  api::logToJson(object, line);
  TEST_ASSERT_EQUAL_UINT32(5, object["seq"].as<uint32_t>());
  TEST_ASSERT_EQUAL_UINT32(1000, object["ts"].as<uint32_t>());
  TEST_ASSERT_EQUAL_STRING("warn", object["level"].as<const char *>());
  TEST_ASSERT_EQUAL_STRING("careful", object["text"].as<const char *>());
}

static void test_apply_json_happy_path() {
  JsonDocument doc;
  TEST_ASSERT_TRUE(parse(
      R"({"hostname":"bench","wifi":{"ssid":"net","password":"pass"},)"
      R"("control":{"setpoint":180,"maxTemperature":260,"outputLimit":75}})",
      doc));

  core::Settings settings = benchConfig();
  String error;
  TEST_ASSERT_TRUE(api::applyJsonToSettings(doc.as<JsonVariantConst>(), settings,
                                            error));
  TEST_ASSERT_EQUAL_STRING("", error.c_str());
  TEST_ASSERT_EQUAL_STRING("bench", settings.hostname);
  TEST_ASSERT_EQUAL_STRING("net", settings.wifiSsid);
  TEST_ASSERT_EQUAL_STRING("pass", settings.wifiPassword);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 180.0f, settings.setpointC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 260.0f, settings.maxTemperatureC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 75.0f, settings.outputLimitPct);
}

static void test_apply_json_rejects_wrong_types() {
  const char *bodies[] = {
      R"({"control":{"setpoint":"hot"}})",
      R"({"control":{"maxTemperature":"hot"}})",
  };
  const char *errors[] = {
      "invalid number: control.setpoint",
      "invalid number: control.maxTemperature",
  };
  for (size_t i = 0; i < 2; ++i) {
    JsonDocument doc;
    TEST_ASSERT_TRUE(parse(bodies[i], doc));
    core::Settings settings = benchConfig();
    String error;
    TEST_ASSERT_FALSE(api::applyJsonToSettings(doc.as<JsonVariantConst>(),
                                               settings, error));
    TEST_ASSERT_EQUAL_STRING(errors[i], error.c_str());
  }
}

static void test_apply_json_requires_object_body() {
  JsonDocument doc;
  TEST_ASSERT_TRUE(parse("5", doc));

  core::Settings settings = benchConfig();
  String error;
  TEST_ASSERT_FALSE(api::applyJsonToSettings(doc.as<JsonVariantConst>(), settings,
                                             error));
  TEST_ASSERT_EQUAL_STRING("body must be a JSON object", error.c_str());
}

static void test_apply_json_ignores_unknown_and_wrong_text() {
  JsonDocument doc;
  TEST_ASSERT_TRUE(parse(
      R"({"nonsense":5,"wifi":{"ssid":7},"control":{"setpoint":190}})", doc));

  core::Settings settings = benchConfig();
  String error;
  TEST_ASSERT_TRUE(api::applyJsonToSettings(doc.as<JsonVariantConst>(), settings,
                                            error));
  // The unknown key and the wrong-typed ssid are ignored; the valid float
  // is still applied and everything ends sanitized.
  TEST_ASSERT_EQUAL_STRING("", settings.wifiSsid);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 190.0f, settings.setpointC);

  // An empty patch is a valid no-op that still sanitizes.
  JsonDocument empty;
  TEST_ASSERT_TRUE(parse("{}", empty));
  TEST_ASSERT_TRUE(api::applyJsonToSettings(empty.as<JsonVariantConst>(),
                                            settings, error));
}

static void test_apply_json_ignores_sensor_group() {
  // Sensor calibration is console-only; the REST path leaves the stored
  // values untouched even if a sensor group slips through past the
  // web-server guard.
  JsonDocument doc;
  TEST_ASSERT_TRUE(parse(
      R"({"sensor":{"offset":99,"pullupOhms":1000}})", doc));

  core::Settings settings = benchConfig();
  String error;
  TEST_ASSERT_TRUE(api::applyJsonToSettings(doc.as<JsonVariantConst>(), settings,
                                            error));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, settings.sensorOffsetC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 4700.0f, settings.ntcPullupOhms);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_state_json_pins_every_key);
  RUN_TEST(test_config_json_pins_every_key);
  RUN_TEST(test_fill_diagnostics_formula);
  RUN_TEST(test_fill_diagnostics_maps_wifi);
  RUN_TEST(test_fill_diagnostics_truncates_copies);
  RUN_TEST(test_sample_json_marks_invalid_null);
  RUN_TEST(test_log_json_uses_level_names);
  RUN_TEST(test_apply_json_happy_path);
  RUN_TEST(test_apply_json_rejects_wrong_types);
  RUN_TEST(test_apply_json_requires_object_body);
  RUN_TEST(test_apply_json_ignores_unknown_and_wrong_text);
  RUN_TEST(test_apply_json_ignores_sensor_group);
  return UNITY_END();
}
