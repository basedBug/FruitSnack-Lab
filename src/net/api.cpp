#include "net/api.h"

#include <cmath>

#include "app/config.h"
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

void fillDiagnostics(core::State &state, const WifiService &wifi) {
  state.freeHeap = ESP.getFreeHeap();
  state.minFreeHeap = ESP.getMinFreeHeap();
  const uint32_t heapSize = ESP.getHeapSize();
  const uint32_t maxAlloc = ESP.getMaxAllocHeap();
  if (heapSize > 0) {
    const uint32_t freePct = static_cast<uint32_t>(
        static_cast<uint64_t>(maxAlloc) * 100ull / heapSize);
    state.heapFragmentation = static_cast<uint8_t>(freePct >= 100 ? 0 : 100 - freePct);
  }
  state.wifiState = wifi.state();
  state.wifiRssi = wifi.rssi();
  core::copyText(state.ipAddress, sizeof(state.ipAddress),
                 wifi.ipAddress().c_str());
  core::copyText(state.hostname, sizeof(state.hostname),
                 wifi.hostname().c_str());
}

void stateToJson(JsonDocument &doc, const core::State &state) {
  JsonObject root = doc.to<JsonObject>();
  root["seq"] = state.seq;
  root["uptime"] = state.uptimeMs;
  root["mode"] = core::modeName(state.mode);
  root["phase"] = core::phaseName(state.phase);
  root["fault"] = core::faultName(state.fault);
  setFinite(root, "setpoint", state.setpointC);
  setFinite(root, "temperature", state.temperatureC);
  setFinite(root, "temperatureRaw", state.temperatureRawC);
  setFinite(root, "output", state.outputPct);
  setFinite(root, "duty", state.duty);
  root["heaterOn"] = state.heaterOn;
  root["pwmReady"] = state.pwmReady;
  setFinite(root, "maxTemperature", state.maxTemperatureC);
  root["loopHz"] = state.loopHz;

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
  setFinite(sensor, "adcMv", state.sensor.adcMillivolts);
  sensor["adcRaw"] = state.sensor.adcRaw;
  setFinite(sensor, "resistance", state.sensor.resistanceOhms);

  JsonObject system = root["system"].to<JsonObject>();
  system["freeHeap"] = state.freeHeap;
  system["minFreeHeap"] = state.minFreeHeap;
  system["heapFragmentation"] = state.heapFragmentation;
  system["wifi"] = core::wifiStateName(state.wifiState);
  system["rssi"] = state.wifiRssi;
  system["ip"] = state.ipAddress;
  system["hostname"] = state.hostname;
}

void configToJson(JsonDocument &doc, const core::Settings &settings) {
  JsonObject root = doc.to<JsonObject>();
  root["hostname"] = settings.hostname;
  root["wifiSsid"] = settings.wifiSsid;
  root["wifiConfigured"] = settings.wifiSsid[0] != '\0';
  setFinite(root, "setpoint", settings.setpointC);
  setFinite(root, "maxTemperature", settings.maxTemperatureC);
  setFinite(root, "outputLimit", settings.outputLimitPct);
  setFinite(root, "sensorOffset", settings.sensorOffsetC);
  setFinite(root, "ntcPullupOhms", settings.ntcPullupOhms);
  setFinite(root, "kp", settings.gains.kp);
  setFinite(root, "ki", settings.gains.ki);
  setFinite(root, "kd", settings.gains.kd);
}

void sampleToJson(JsonArray &array, const core::Sample &sample) {
  JsonObject object = array.add<JsonObject>();
  object["t"] = sample.tMs;
  setFinite(object, "temp", sample.temperatureC);
  setFinite(object, "sp", sample.setpointC);
  setFinite(object, "out", sample.outputPct);
  setFinite(object, "duty", sample.duty);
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
  if (object["wifiSsid"].is<const char *>()) {
    core::copyText(settings.wifiSsid, sizeof(settings.wifiSsid),
                   object["wifiSsid"]);
  }
  if (object["wifiPassword"].is<const char *>()) {
    core::copyText(settings.wifiPassword, sizeof(settings.wifiPassword),
                   object["wifiPassword"]);
  }

  struct FloatField {
    const char *key;
    float *value;
  };
  const FloatField fields[] = {
      {"setpoint", &settings.setpointC},
      {"maxTemperature", &settings.maxTemperatureC},
      {"outputLimit", &settings.outputLimitPct},
      {"sensorOffset", &settings.sensorOffsetC},
      {"ntcPullupOhms", &settings.ntcPullupOhms},
      {"kp", &settings.gains.kp},
      {"ki", &settings.gains.ki},
      {"kd", &settings.gains.kd},
  };
  for (const FloatField &field : fields) {
    if (!object[field.key].isNull()) {
      if (!readFloat(object[field.key], *field.value)) {
        error = String("invalid number: ") + field.key;
        return false;
      }
    }
  }

  core::sanitizeSettings(settings);
  return true;
}

}  // namespace api
