#include <unity.h>

#include <cmath>
#include <cstring>

#include "core/settings.h"

void setUp() {}
void tearDown() {}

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

// The lower bounds and the non-finite guards: a setpoint below the floor
// clamps up, a NaN gain or setpoint reads as zero, and an empty or
// malformed hostname falls back to the default.
static void test_settings_sanitize_lower_bounds_and_nonfinite() {
  core::Settings settings = core::defaultSettings();
  settings.setpointC = -50.0f;
  settings.gains.ki = std::nan("");
  settings.hostname[0] = '\0';

  core::sanitizeSettings(settings);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, core::kMinSetpointC, settings.setpointC);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, settings.gains.ki);
  TEST_ASSERT_EQUAL_STRING("fruitsnack", settings.hostname);

  // A hostname beginning with '-' or '.' is malformed and replaced.
  std::strcpy(settings.hostname, "-bad");
  core::sanitizeSettings(settings);
  TEST_ASSERT_EQUAL_STRING("fruitsnack", settings.hostname);

  // A non-finite setpoint reads as zero, then clamps normally.
  settings.setpointC = std::nan("");
  core::sanitizeSettings(settings);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, settings.setpointC);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_settings_sanitize);
  RUN_TEST(test_settings_sanitize_lower_bounds_and_nonfinite);
  return UNITY_END();
}
