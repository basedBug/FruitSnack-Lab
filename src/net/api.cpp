#include "net/api.h"

#include <cmath>

#include "config/config.h"
#include "core/settings.h"
#include "core/text.h"

namespace api {
namespace {

void setFinite(JsonObject &object, const char *key, float value) {
  if (std::isfinite(value)) {
    object[key] = value;
  } else {
    object[key] = nullptr;
  }
}

bool readFloat(JsonVariantConst value, float &out) {
  if (!value.is<float>()) return false;
  out = value.as<float>();
  return true;
}

}  // namespace

void fillDiagnostics(core::Diagnostics &diag, const WifiService &wifi) {
  diag.freeHeap = ESP.getFreeHeap();
  diag.minFreeHeap = ESP.getMinFreeHeap();
  const uint32_t maxAlloc = ESP.getMaxAllocHeap();
  if (diag.freeHeap > 0) {
    // ESP-IDF defines fragmentation as 100 minus the largest free block
    // as a share of the FREE heap, not of the total heap.
    const uint32_t largestPct = static_cast<uint32_t>(
        static_cast<uint64_t>(maxAlloc) * 100ull / diag.freeHeap);
    diag.heapFragmentation =
        static_cast<uint8_t>(largestPct >= 100 ? 0 : 100 - largestPct);
  }
  diag.wifiState = wifi.state();
  diag.wifiRssi = wifi.rssi();
  core::copyText(diag.ipAddress, sizeof(diag.ipAddress),
                 wifi.ipAddress().c_str());
  core::copyText(diag.hostname, sizeof(diag.hostname),
                 wifi.hostname().c_str());
}

void stateToJson(JsonDocument &doc, const core::State &state) {
  JsonObject root = doc.to<JsonObject>();
  root["seq"] = state.seq;
  root["uptime"] = state.uptimeMs;

  JsonObject control = root["control"].to<JsonObject>();
  control["mode"] = core::modeName(state.mode);
  control["phase"] = core::phaseName(state.phase);
  control["fault"] = core::faultName(state.fault);
  setFinite(control, "setpoint", state.setpointC);
  setFinite(control, "output", state.outputPct);
  control["heaterOn"] = state.heaterOn;
  control["pwmReady"] = state.pwmReady;
  setFinite(control, "maxTemperature", state.maxTemperatureC);
  control["loopHz"] = state.loopHz;

  JsonObject pid = root["pid"].to<JsonObject>();
  JsonObject gains = pid["gains"].to<JsonObject>();
  setFinite(gains, "kp", state.gains.kp);
  setFinite(gains, "ki", state.gains.ki);
  setFinite(gains, "kd", state.gains.kd);
  JsonObject terms = pid["terms"].to<JsonObject>();
  setFinite(terms, "p", state.terms.p);
  setFinite(terms, "i", state.terms.i);
  setFinite(terms, "d", state.terms.d);
  terms["saturated"] = state.terms.saturated;

  JsonObject sensor = root["sensor"].to<JsonObject>();
  sensor["status"] = core::sensorStatusName(state.sensor.status);
  sensor["valid"] = state.sensor.valid;
  setFinite(sensor, "temperature", state.temperatureC);
  setFinite(sensor, "temperatureRaw", state.temperatureRawC);
  setFinite(sensor, "adcMv", state.sensor.adcMillivolts);
  sensor["adcCounts"] = state.sensor.adcRaw;
  setFinite(sensor, "resistance", state.sensor.resistanceOhms);

  JsonObject system = root["system"].to<JsonObject>();
  const core::Diagnostics &diag = state.diagnostics;
  system["freeHeap"] = diag.freeHeap;
  system["minFreeHeap"] = diag.minFreeHeap;
  system["heapFragmentation"] = diag.heapFragmentation;
  system["wifi"] = core::wifiStateName(diag.wifiState);
  system["rssi"] = diag.wifiRssi;
  system["ip"] = diag.ipAddress;
  system["hostname"] = diag.hostname;
}

void configToJson(JsonDocument &doc, const core::Settings &settings) {
  JsonObject root = doc.to<JsonObject>();
  root["hostname"] = settings.hostname;

  JsonObject wifi = root["wifi"].to<JsonObject>();
  wifi["ssid"] = settings.wifiSsid;
  wifi["configured"] = settings.wifiSsid[0] != '\0';

  JsonObject control = root["control"].to<JsonObject>();
  setFinite(control, "setpoint", settings.setpointC);
  setFinite(control, "maxTemperature", settings.maxTemperatureC);
  setFinite(control, "outputLimit", settings.outputLimitPct);

  JsonObject pid = root["pid"].to<JsonObject>();
  setFinite(pid, "kp", settings.gains.kp);
  setFinite(pid, "ki", settings.gains.ki);
  setFinite(pid, "kd", settings.gains.kd);

  JsonObject sensor = root["sensor"].to<JsonObject>();
  setFinite(sensor, "offset", settings.sensorOffsetC);
  setFinite(sensor, "pullupOhms", settings.ntcPullupOhms);
}

void sampleToJson(JsonArray &array, const core::Sample &sample) {
  JsonObject object = array.add<JsonObject>();
  object["t"] = sample.tMs;
  setFinite(object, "temp", sample.temperatureC);
  setFinite(object, "sp", sample.setpointC);
  setFinite(object, "out", sample.outputPct);
}

void logToJson(JsonObject &object, const LogLine &line) {
  object["seq"] = line.seq;
  object["ts"] = line.tsMs;
  object["level"] = logLevelName(line.level);
  object["text"] = line.text;
}

bool applyJsonToSettings(JsonVariantConst json, core::Settings &settings,
                         String &error) {
  if (!json.is<JsonObjectConst>()) {
    error = "body must be a JSON object";
    return false;
  }

  JsonObjectConst object = json.as<JsonObjectConst>();
  if (object["hostname"].is<const char *>()) {
    core::copyText(settings.hostname, sizeof(settings.hostname),
                   object["hostname"]);
  }
  struct TextField {
    const char *group;
    const char *key;
    char *value;
    size_t size;
  };
  const TextField textFields[] = {
      {"wifi", "ssid", settings.wifiSsid, sizeof(settings.wifiSsid)},
      {"wifi", "password", settings.wifiPassword,
       sizeof(settings.wifiPassword)},
  };
  for (const TextField &field : textFields) {
    JsonVariantConst value = object[field.group][field.key];
    if (value.is<const char *>()) {
      core::copyText(field.value, field.size, value);
    }
  }

  struct FloatField {
    const char *group;
    const char *key;
    float *value;
  };
  const FloatField fields[] = {
      {"control", "setpoint", &settings.setpointC},
      {"control", "maxTemperature", &settings.maxTemperatureC},
      {"control", "outputLimit", &settings.outputLimitPct},
      {"sensor", "offset", &settings.sensorOffsetC},
      {"sensor", "pullupOhms", &settings.ntcPullupOhms},
  };
  for (const FloatField &field : fields) {
    JsonVariantConst value = object[field.group][field.key];
    if (!value.isNull()) {
      if (!readFloat(value, *field.value)) {
        error = String("invalid number: ") + field.group + "." + field.key;
        return false;
      }
    }
  }

  core::sanitizeSettings(settings);
  return true;
}

}  // namespace api
