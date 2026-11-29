// Host shadow for src/platform/uart_service.h. The app binds a console
// line handler into the service; the shadow captures it so tests can drive
// the uart -> router -> store chain end to end. The UART byte machinery
// (framing, binary mode, telemetry gating) is firmware territory and lives
// behind the real implementation.
#pragma once

#include <functional>
#include <stdint.h>

#include <Arduino.h>

#include "core/types.h"
#include "platform/logger.h"

class UartService;

using MockLineHandler = std::function<bool(const String &, String &)>;
inline MockLineHandler g_mockUartHandler;

class UartService {
 public:
  using LineHandler = MockLineHandler;

  void begin(Stream *, Logger *) {}
  void setLineHandler(LineHandler handler) {
    g_mockUartHandler = std::move(handler);
  }
  void loop(uint32_t, const core::State &) {}

  LineHandler handler() const { return g_mockUartHandler; }
};
