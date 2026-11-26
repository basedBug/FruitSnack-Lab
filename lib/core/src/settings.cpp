#include <cmath>
#include <cstring>

#include "core/settings.h"

namespace core {
namespace {

void copyText(char *dst, size_t capacity, const char *src) {
  if (capacity == 0) return;
  if (src == nullptr) {
    dst[0] = '\0';
    return;
  }
  size_t n = 0;
  while (src[n] != '\0' && n + 1 < capacity) {
    dst[n] = src[n];
    ++n;
  }
  dst[n] = '\0';
}

float sanitizeGain(float value) {
  if (!std::isfinite(value) || value < 0.0f) return 0.0f;
  if (value > 10000.0f) return 10000.0f;
  return value;
}

void sanitizeHostname(char *hostname, size_t capacity) {
  hostname[capacity - 1] = '\0';
  if (hostname[0] == '\0') {
    copyText(hostname, capacity, "fruitsnack");
    return;
  }
  bool valid = true;
  for (size_t i = 0; hostname[i] != '\0'; ++i) {
    char c = hostname[i];
    if (c >= 'A' && c <= 'Z') {
      hostname[i] = static_cast<char>(c - 'A' + 'a');
      c = hostname[i];
    }
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) {
      valid = false;
      break;
    }
  }
  if (!valid || hostname[0] == '-' || hostname[0] == '.') {
    copyText(hostname, capacity, "fruitsnack");
  }
}

}  // namespace

Settings defaultSettings() {
  Settings settings;
  settings.version = 1;
  copyText(settings.hostname, sizeof(settings.hostname), "fruitsnack");
  settings.setpointC = 0.0f;
  settings.maxTemperatureC = kDefaultMaxTemperatureC;
  settings.outputLimitPct = kDefaultOutputLimitPct;
  settings.sensorOffsetC = kDefaultSensorOffsetC;
  settings.ntcPullupOhms = kDefaultNtcPullupOhms;
  settings.gains = PidGains{};
  return settings;
}

bool sanitizeSettings(Settings &settings) {
  settings.version = 1;
  settings.hostname[sizeof(settings.hostname) - 1] = '\0';
  settings.wifiSsid[sizeof(settings.wifiSsid) - 1] = '\0';
  settings.wifiPassword[sizeof(settings.wifiPassword) - 1] = '\0';
  sanitizeHostname(settings.hostname, sizeof(settings.hostname));

  if (!std::isfinite(settings.maxTemperatureC)) {
    settings.maxTemperatureC = kDefaultMaxTemperatureC;
  } else {
    if (settings.maxTemperatureC < 0.0f) settings.maxTemperatureC = 0.0f;
    if (settings.maxTemperatureC > kSensorMaxValidC) {
      settings.maxTemperatureC = kSensorMaxValidC;
    }
  }

  if (!std::isfinite(settings.setpointC)) settings.setpointC = 0.0f;
  if (settings.setpointC < kMinSetpointC) settings.setpointC = kMinSetpointC;
  if (settings.setpointC > settings.maxTemperatureC) {
    settings.setpointC = settings.maxTemperatureC;
  }

  if (!std::isfinite(settings.outputLimitPct)) {
    settings.outputLimitPct = kDefaultOutputLimitPct;
  }
  if (settings.outputLimitPct < 0.0f) settings.outputLimitPct = 0.0f;
  if (settings.outputLimitPct > 100.0f) settings.outputLimitPct = 100.0f;

  if (!std::isfinite(settings.sensorOffsetC)) settings.sensorOffsetC = 0.0f;
  if (settings.sensorOffsetC < -50.0f) settings.sensorOffsetC = -50.0f;
  if (settings.sensorOffsetC > 50.0f) settings.sensorOffsetC = 50.0f;

  if (!std::isfinite(settings.ntcPullupOhms) || settings.ntcPullupOhms <= 0.0f) {
    settings.ntcPullupOhms = kDefaultNtcPullupOhms;
  }
  if (settings.ntcPullupOhms < 100.0f) settings.ntcPullupOhms = 100.0f;
  if (settings.ntcPullupOhms > 1000000.0f) settings.ntcPullupOhms = 1000000.0f;

  settings.gains.kp = sanitizeGain(settings.gains.kp);
  settings.gains.ki = sanitizeGain(settings.gains.ki);
  settings.gains.kd = sanitizeGain(settings.gains.kd);
  return true;
}

}  // namespace core
