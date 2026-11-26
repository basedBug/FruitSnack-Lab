#include "net/web_server.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include <cmath>
#include <cstring>
#include <new>

#include "platform/logger.h"

namespace {

constexpr const char *kIndexPath = "/index.html";
constexpr size_t kMaxGraphSamples = 400;

String jsonString(JsonDocument &doc) {
  String out;
  out.reserve(1024);
  serializeJson(doc, out);
  return out;
}

}  // namespace

WebServer::WebServer() = default;
WebServer::~WebServer() = default;

void WebServer::begin(SettingsStore &settings, WifiService &wifi, Logger &logger,
                      StateProvider stateProvider, SampleProvider sampleProvider,
                      CommandHandler commandHandler, CommandSink commandSink) {
  settings_ = &settings;
  wifi_ = &wifi;
  logger_ = &logger;
  stateProvider_ = std::move(stateProvider);
  sampleProvider_ = std::move(sampleProvider);
  commandHandler_ = std::move(commandHandler);
  commandSink_ = std::move(commandSink);

  mounted_ = LittleFS.begin(false, "/littlefs", 10, "storage");
  if (!mounted_) {
    mounted_ = LittleFS.begin(false, "/littlefs", 10, "littlefs");
  }
  if (!mounted_) {
    mounted_ = LittleFS.begin(false, "/littlefs", 10, "spiffs");
  }
  if (!mounted_) {
    gLogger.error("littlefs: mount failed, the dashboard is unavailable");
  }

  events_.onConnect([this](AsyncEventSourceClient *client) {
    JsonDocument hello;
    hello["fw"] = FW_NAME;
    hello["version"] = FW_VERSION;
    hello["protocol"] = 1;
    hello["clients"] = events_.count();
    client->send(jsonString(hello), "hello", millis(), 1000);
    lastSampleMs_ = millis();
  });

  server_.addHandler(&events_);

  server_.on("/api/state", HTTP_GET,
             [this](AsyncWebServerRequest *request) { handleState(request); });
  server_.on("/api/config", HTTP_GET,
             [this](AsyncWebServerRequest *request) { handleConfigGet(request); });
  server_.on("/api/telemetry", HTTP_GET,
             [this](AsyncWebServerRequest *request) { handleTelemetry(request); });
  server_.on("/api/logs", HTTP_GET,
             [this](AsyncWebServerRequest *request) { handleLogs(request); });
  server_.on("/api/info", HTTP_GET,
             [this](AsyncWebServerRequest *request) { handleInfo(request); });
  server_.on("/api/reboot", HTTP_POST,
             [this](AsyncWebServerRequest *request) { handleReboot(request); });

  server_.on("/api/config", HTTP_POST,
             [this](AsyncWebServerRequest *request, JsonVariant &json) {
               handleConfigPost(request, json);
             });
  server_.on("/api/setpoint", HTTP_POST,
             [this](AsyncWebServerRequest *request, JsonVariant &json) {
               handleSetpoint(request, json);
             });
  server_.on("/api/mode", HTTP_POST,
             [this](AsyncWebServerRequest *request, JsonVariant &json) {
               handleMode(request, json);
             });
  server_.on("/api/manual", HTTP_POST,
             [this](AsyncWebServerRequest *request, JsonVariant &json) {
               handleManual(request, json);
             });
  server_.on("/api/pid", HTTP_POST,
             [this](AsyncWebServerRequest *request, JsonVariant &json) {
               handlePid(request, json);
             });
  server_.on("/api/console", HTTP_POST,
             [this](AsyncWebServerRequest *request, JsonVariant &json) {
               handleConsole(request, json);
             });

  if (mounted_) {
    server_.serveStatic("/", LittleFS, "/")
        .setDefaultFile("index.html")
        .setTryGzipFirst(false)
        .setCacheControl("no-cache");
  }

  server_.onNotFound([this](AsyncWebServerRequest *request) {
    handleNotFound(request);
  });

  server_.begin();
  gLogger.info("web: listening on port %u", static_cast<unsigned>(HTTP_PORT));
}

void WebServer::loop(uint32_t nowMs) {
  if (events_.count() == 0) return;
  pushEvents(nowMs);
}

size_t WebServer::clientCount() const {
  return events_.count();
}

void WebServer::pushEvents(uint32_t nowMs) {
  if (nowMs - lastStateMs_ >= 200) {
    lastStateMs_ = nowMs;
    JsonDocument doc;
    api::stateToJson(doc, stateProvider_());
    const AsyncEventSource::SendStatus status =
        events_.send(jsonString(doc), "state", nowMs, 1000);
    (void)status;
  }

  if (nowMs - lastSampleMs_ >= 1000) {
    core::Sample samples[60];
    const size_t count = sampleProvider_(lastSampleMs_, samples, 60);
    if (count > 0) {
      JsonDocument doc;
      JsonArray array = doc.to<JsonArray>();
      for (size_t i = 0; i < count; ++i) api::sampleToJson(array, samples[i]);
      const AsyncEventSource::SendStatus status =
          events_.send(jsonString(doc), "samples", nowMs, 1000);
      if (status != AsyncEventSource::DISCARDED) {
        lastSampleMs_ = samples[count - 1].tMs;
      }
    }
  }

  if (nowMs - lastLogMs_ >= 200) {
    lastLogMs_ = nowMs;
    LogLine lines[20];
    const size_t count = logger_->recentSince(lastLogSeq_, lines, 20);
    uint32_t delivered = lastLogSeq_;
    for (size_t i = 0; i < count; ++i) {
      JsonDocument doc;
      JsonObject object = doc.to<JsonObject>();
      api::logToJson(object, lines[i]);
      const AsyncEventSource::SendStatus status =
          events_.send(jsonString(doc), "log", lines[i].seq, 1000);
      if (status == AsyncEventSource::DISCARDED) break;
      delivered = lines[i].seq;
    }
    lastLogSeq_ = delivered;
  }
}

void WebServer::sendJson(AsyncWebServerRequest *request, int status,
                         JsonDocument &doc) {
  String out = jsonString(doc);
  request->send(status, "application/json", out);
}

void WebServer::sendError(AsyncWebServerRequest *request, int status,
                          const String &message) {
  JsonDocument doc;
  doc["ok"] = false;
  doc["error"] = message;
  sendJson(request, status, doc);
}

void WebServer::handleState(AsyncWebServerRequest *request) {
  JsonDocument doc;
  api::stateToJson(doc, stateProvider_());
  sendJson(request, 200, doc);
}

void WebServer::handleConfigGet(AsyncWebServerRequest *request) {
  JsonDocument doc;
  api::configToJson(doc, settings_->current());
  sendJson(request, 200, doc);
}

void WebServer::handleConfigPost(AsyncWebServerRequest *request,
                                 JsonVariant &json) {
  core::Settings stored = settings_->current();
  String error;
  if (!api::applyJsonToSettings(json, stored, error)) {
    sendError(request, 400, error);
    return;
  }

  // A limits or calibration save must not revert gains that were applied
  // live but not persisted yet. Only an explicit gain patch replaces them.
  const bool patchGains = !json["kp"].isNull() || !json["ki"].isNull() ||
                          !json["kd"].isNull();
  core::Settings applied = stored;
  if (!patchGains && stateProvider_) applied.gains = stateProvider_().gains;

  Command command;
  command.type = Command::Type::ApplySettings;
  command.settings = applied;
  if (!enqueue(command)) {
    sendError(request, 503, "command queue full");
    return;
  }

  settings_->update(stored);
  JsonDocument doc;
  doc["ok"] = true;
  sendJson(request, 200, doc);
}

void WebServer::handleTelemetry(AsyncWebServerRequest *request) {
  uint32_t since = 0;
  size_t limit = kMaxGraphSamples;
  if (request->hasParam("since")) {
    const long value = request->getParam("since")->value().toInt();
    if (value > 0) since = static_cast<uint32_t>(value);
  }
  if (request->hasParam("limit")) {
    const long value = request->getParam("limit")->value().toInt();
    if (value > 0 && value < static_cast<long>(kMaxGraphSamples)) {
      limit = static_cast<size_t>(value);
    }
  }

  core::Sample *samples = new (std::nothrow) core::Sample[limit];
  if (samples == nullptr) {
    sendError(request, 500, "out of memory");
    return;
  }
  const size_t count = sampleProvider_(since, samples, limit);

  JsonDocument doc;
  JsonArray array = doc["samples"].to<JsonArray>();
  for (size_t i = 0; i < count; ++i) api::sampleToJson(array, samples[i]);
  delete[] samples;
  sendJson(request, 200, doc);
}

void WebServer::handleLogs(AsyncWebServerRequest *request) {
  uint32_t since = 0;
  if (request->hasParam("since")) {
    const long value = request->getParam("since")->value().toInt();
    if (value > 0) since = static_cast<uint32_t>(value);
  }

  LogLine *lines = new (std::nothrow) LogLine[MAX_LOG_RESPONSE_LINES];
  if (lines == nullptr) {
    sendError(request, 500, "out of memory");
    return;
  }
  const size_t count = logger_->recentSince(since, lines, MAX_LOG_RESPONSE_LINES);

  JsonDocument doc;
  JsonArray array = doc["lines"].to<JsonArray>();
  for (size_t i = 0; i < count; ++i) {
    JsonObject object = array.add<JsonObject>();
    api::logToJson(object, lines[i]);
  }
  delete[] lines;
  sendJson(request, 200, doc);
}

void WebServer::handleInfo(AsyncWebServerRequest *request) {
  JsonDocument doc;
  doc["firmware"] = FW_NAME;
  doc["version"] = FW_VERSION;
  doc["chip"] = ESP.getChipModel();
  doc["sdk"] = ESP.getSdkVersion();
  doc["core"] = ESP.getCoreVersion();
  doc["heapSize"] = ESP.getHeapSize();
  doc["freeHeap"] = ESP.getFreeHeap();
  doc["minFreeHeap"] = ESP.getMinFreeHeap();
  doc["flashSize"] = ESP.getFlashChipSize();
  doc["psramSize"] = ESP.getPsramSize();
  doc["uptime"] = millis();
  doc["ip"] = wifi_->ipAddress().c_str();
  doc["rssi"] = wifi_->rssi();
  doc["hostname"] = wifi_->hostname().c_str();
  doc["wifi"] = core::wifiStateName(wifi_->state());
  doc["dashboard"] = mounted_ && LittleFS.exists(kIndexPath);
  doc["littlefsTotal"] = mounted_ ? LittleFS.totalBytes() : 0;
  doc["littlefsUsed"] = mounted_ ? LittleFS.usedBytes() : 0;
  sendJson(request, 200, doc);
}

void WebServer::handleConsole(AsyncWebServerRequest *request, JsonVariant &json) {
  const String command = json["command"] | "";
  if (command.isEmpty()) {
    sendError(request, 400, "missing command");
    return;
  }
  const CommandReply reply = commandHandler_(command);
  JsonDocument doc;
  doc["ok"] = reply.ok;
  doc["text"] = reply.text;
  sendJson(request, 200, doc);
}

void WebServer::handleSetpoint(AsyncWebServerRequest *request, JsonVariant &json) {
  if (!json["value"].is<float>()) {
    sendError(request, 400, "missing value");
    return;
  }
  const float value = json["value"].as<float>();
  const CommandReply reply = commandHandler_("set " + String(value, 2));
  if (!reply.ok) {
    sendError(request, 400, reply.text);
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  doc["text"] = reply.text;
  sendJson(request, 200, doc);
}

void WebServer::handleMode(AsyncWebServerRequest *request, JsonVariant &json) {
  const String mode = json["mode"] | "";
  if (mode.isEmpty()) {
    sendError(request, 400, "missing mode");
    return;
  }
  const CommandReply reply = commandHandler_("mode " + mode);
  if (!reply.ok) {
    sendError(request, 400, reply.text);
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  doc["text"] = reply.text;
  sendJson(request, 200, doc);
}

void WebServer::handleManual(AsyncWebServerRequest *request, JsonVariant &json) {
  if (!json["duty"].is<float>()) {
    sendError(request, 400, "missing duty");
    return;
  }
  const float duty = json["duty"].as<float>();
  const CommandReply reply = commandHandler_("manual " + String(duty, 2));
  if (!reply.ok) {
    sendError(request, 400, reply.text);
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  doc["text"] = reply.text;
  sendJson(request, 200, doc);
}

void WebServer::handlePid(AsyncWebServerRequest *request, JsonVariant &json) {
  if (!json["kp"].is<float>() || !json["ki"].is<float>() || !json["kd"].is<float>()) {
    sendError(request, 400, "missing kp, ki or kd");
    return;
  }
  const bool persist = json["persist"] | false;
  const String command = "pid " + String(json["kp"].as<float>(), 4) + " " +
                         String(json["ki"].as<float>(), 4) + " " +
                         String(json["kd"].as<float>(), 4);
  const CommandReply reply = commandHandler_(command);
  if (!reply.ok) {
    sendError(request, 400, reply.text);
    return;
  }

  if (persist) {
    core::Settings settings = settings_->current();
    settings.gains.kp = json["kp"].as<float>();
    settings.gains.ki = json["ki"].as<float>();
    settings.gains.kd = json["kd"].as<float>();
    core::sanitizeSettings(settings);
    settings_->update(settings);
    if (!settings_->saveNow()) {
      sendError(request, 500, "gains applied but NVS save failed");
      return;
    }
  }

  JsonDocument doc;
  doc["ok"] = true;
  doc["text"] = persist ? "pid gains saved" : reply.text;
  sendJson(request, 200, doc);
}

void WebServer::handleReboot(AsyncWebServerRequest *request) {
  const CommandReply reply = commandHandler_("reboot");
  if (!reply.ok) {
    sendError(request, 500, reply.text);
    return;
  }
  JsonDocument doc;
  doc["ok"] = true;
  sendJson(request, 200, doc);
}

void WebServer::handleNotFound(AsyncWebServerRequest *request) {
  const bool isGet = request->method() == HTTP_GET;
  if (isGet && request->url().startsWith("/api/")) {
    sendError(request, 404, "not found");
    return;
  }
  if (isGet) {
    if (mounted_ && LittleFS.exists(kIndexPath)) {
      request->send(LittleFS, kIndexPath, "text/html");
    } else {
      sendDashboardMissing(request);
    }
    return;
  }
  request->send(404, "text/plain", "not found");
}

void WebServer::sendDashboardMissing(AsyncWebServerRequest *request) {
  const char *page =
      "<!doctype html><html><head><meta charset=\"utf-8\">"
      "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
      "<title>FruitSnack - dashboard missing</title>"
      "<style>body{font-family:system-ui,sans-serif;background:#f4f4f1;color:#17171a;"
      "display:grid;place-items:center;min-height:100vh;margin:0}"
      "main{max-width:34rem;padding:2rem;background:#fff;border:1px solid #e4e3dd;"
      "border-radius:12px}code{background:#efefea;padding:.15rem .4rem;border-radius:4px}"
      "</style></head><body><main><h1>Dashboard not installed</h1>"
      "<p>The firmware and API are running, but the dashboard was not found in "
      "LittleFS.</p><p>Flash it with <code>pio run -t uploadfs</code>.</p>"
      "<p><a href=\"/api/info\">/api/info</a></p></main></body></html>";
  request->send(503, "text/html", page);
}

bool WebServer::enqueue(const Command &command) {
  return commandSink_ ? commandSink_(command) : false;
}
