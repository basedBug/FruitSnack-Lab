// UART console + MATLAB/Simulink telemetry tap.
#pragma once

#include <Arduino.h>

#include <functional>

#include "core/types.h"
#include "platform/logger.h"

class UartService {
 public:
  using LineHandler = std::function<bool(const String &line, String &output)>;

  void begin(Stream *uart, Logger *logger);
  void setLineHandler(LineHandler handler);
  void loop(uint32_t nowMs, const core::State &state);

 private:
  void sendTelemetry(const core::State &state);
  void executeLine();

  Stream *uart_ = nullptr;
  Logger *logger_ = nullptr;
  LineHandler handler_;
  String line_;
  bool binaryMode_ = false;
  bool lastWasCr_ = false;
  uint32_t lastTelemetryMs_ = 0;
};
