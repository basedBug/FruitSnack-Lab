// Table-driven console command router shared by UART and the web console.
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <functional>

#include "app/command_types.h"
#include "control/heater_controller.h"
#include "core/types.h"
#include "platform/settings_store.h"
#include "platform/wifi_service.h"

class CommandRouter {
 public:
  using StateProvider = std::function<core::State()>;
  using TelemetryProvider = std::function<size_t(core::Sample *, size_t)>;
  using RestartHandler = std::function<bool()>;

  void begin(SettingsStore &settings, WifiService &wifi, QueueHandle_t commandQueue,
             StateProvider stateProvider, TelemetryProvider telemetryProvider,
             RestartHandler restartHandler);

  CommandReply execute(const String &line);

 private:
  using Handler = CommandReply (CommandRouter::*)(const String *args, int count);
  struct Entry {
    const char *name;
    Handler handler;
  };

  static const Entry kCommands[];
  static const size_t kCommandCount;

  CommandReply cmdHelp(const String *args, int count);
  CommandReply cmdStatus(const String *args, int count);
  CommandReply cmdSet(const String *args, int count);
  CommandReply cmdMode(const String *args, int count);
  CommandReply cmdManual(const String *args, int count);
  CommandReply cmdPid(const String *args, int count);
  CommandReply cmdConfig(const String *args, int count);
  CommandReply cmdSensor(const String *args, int count);
  CommandReply cmdGraph(const String *args, int count);
  CommandReply cmdClear(const String *args, int count);
  CommandReply cmdSave(const String *args, int count);
  CommandReply cmdWifi(const String *args, int count);
  CommandReply cmdInfo(const String *args, int count);
  CommandReply cmdReboot(const String *args, int count);

  bool enqueue(const Command &command);

  SettingsStore *settings_ = nullptr;
  WifiService *wifi_ = nullptr;
  QueueHandle_t queue_ = nullptr;
  StateProvider stateProvider_;
  TelemetryProvider telemetryProvider_;
  RestartHandler restartHandler_;
};
