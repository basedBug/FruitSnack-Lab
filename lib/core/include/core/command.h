// Queued control command: the message the console router and the web API hand
// to the control task. Pure POD over core types, so it stays host-testable.
#pragma once

#include <stdint.h>

#include "core/types.h"

namespace core {

struct Command {
  enum class Type : uint8_t {
    SetMode,
    SetSetpoint,
    SetManualDuty,
    SetGains,
    ApplySettings,
    ClearTelemetry,
  };

  Type type = Type::SetMode;
  Mode mode = Mode::Off;
  float value = 0.0f;
  PidGains gains{};
  Settings settings{};
};

}  // namespace core
