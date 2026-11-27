// REST + Server-Sent Events server.
#pragma once

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

#include <functional>

#include "app/command_types.h"
#include "app/config.h"
#include "control/heater_controller.h"
#include "core/types.h"
#include "net/api.h"
#include "platform/logger.h"
#include "platform/settings_store.h"
#include "platform/wifi_service.h"

class WebServer {
 public:
  using StateProvider = std::function<core::State()>;
  using SampleProvider = std::function<size_t(uint32_t, core::Sample *, size_t)>;
  using CommandHandler = std::function<CommandReply(const String &)>;
  using CommandSink = std::function<bool(const Command &)>;

  WebServer();
  ~WebServer();

  WebServer(const WebServer &) = delete;
  WebServer &operator=(const WebServer &) = delete;

  void begin(SettingsStore &settings, WifiService &wifi, Logger &logger,
             StateProvider stateProvider, SampleProvider sampleProvider,
             CommandHandler commandHandler, CommandSink commandSink);
  void loop(uint32_t nowMs);
  size_t clientCount() const;

 private:
  void handleState(AsyncWebServerRequest *request);
  void handleConfigGet(AsyncWebServerRequest *request);
  void handleConfigPost(AsyncWebServerRequest *request, JsonVariant &json);
  void handleTelemetry(AsyncWebServerRequest *request);
  void handleLogs(AsyncWebServerRequest *request);
  void handleInfo(AsyncWebServerRequest *request);
  void handleConsole(AsyncWebServerRequest *request, JsonVariant &json);
  void handleSetpoint(AsyncWebServerRequest *request, JsonVariant &json);
  void handleMode(AsyncWebServerRequest *request, JsonVariant &json);
  void handleManual(AsyncWebServerRequest *request, JsonVariant &json);
  void handlePid(AsyncWebServerRequest *request, JsonVariant &json);
  void handleReboot(AsyncWebServerRequest *request);
  void handleNotFound(AsyncWebServerRequest *request);

  bool enqueue(const Command &command);
  void sendJson(AsyncWebServerRequest *request, int status, JsonDocument &doc);
  void sendError(AsyncWebServerRequest *request, int status, const String &message);
  void sendCommandReply(AsyncWebServerRequest *request,
                        const CommandReply &reply, int failStatus,
                        const char *successText = nullptr);
  void sendDashboardMissing(AsyncWebServerRequest *request);
  void pushEvents(uint32_t nowMs);

  AsyncWebServer server_{HTTP_PORT};
  AsyncEventSource events_{"/api/events"};
  SettingsStore *settings_ = nullptr;
  WifiService *wifi_ = nullptr;
  Logger *logger_ = nullptr;
  StateProvider stateProvider_;
  SampleProvider sampleProvider_;
  CommandHandler commandHandler_;
  CommandSink commandSink_;

  uint32_t lastStateMs_ = 0;
  uint32_t lastSampleMs_ = 0;
  uint32_t lastLogMs_ = 0;
  uint32_t lastLogSeq_ = 0;
  bool mounted_ = false;
};
