// Application composition root and task ownership.
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include <atomic>

#include "app/command_router.h"
#include "app/command_types.h"
#include "control/heater_controller.h"
#include "core/command.h"
#include "core/settings.h"
#include "core/types.h"
#include "net/web_server.h"
#include "platform/logger.h"
#include "platform/settings_store.h"
#include "platform/status_led.h"
#include "platform/uart_service.h"
#include "platform/wifi_service.h"

class App {
 public:
  void begin();

  bool enqueueCommand(const core::Command &command);
  core::State snapshot();

 private:
  static void controlTaskEntry(void *arg);
  static void ioTaskEntry(void *arg);

  void runControl();
  void runIo();
  void markActivity();
  void applyCompileTimeDefaults(core::Settings &settings);
  bool scheduleRestart();

  SettingsStore settingsStore_;
  WifiService wifi_;
  HeaterController controller_;
  CommandRouter commands_;
  WebServer web_;
  UartService uart_;
  StatusLed led_;

  QueueHandle_t commandQueue_ = nullptr;
  QueueHandle_t stateQueue_ = nullptr;

  uint32_t lastSettingsRevision_ = 0;
  uint32_t lastLedMs_ = 0;
  uint32_t lastStateSeq_ = 0;
  uint32_t lastStateChangeMs_ = 0;
  uint32_t bootLedStartMs_ = 0;
  uint32_t lastClientPollMs_ = 0;
  size_t dashboardClients_ = 0;
  std::atomic<uint32_t> lastActivityMs_{0};
  volatile bool rebootPending_ = false;
};

extern App gApp;
