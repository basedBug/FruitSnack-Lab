#include <unity.h>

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

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_settings_sanitize);
  return UNITY_END();
}
