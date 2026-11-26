// WS2812 status mapping. Pure colour/pattern selection so it can be tested
// without the LED driver.
#pragma once

#include <stdint.h>

#include "core/types.h"

namespace core {

struct LedFrame {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
};

/// Inputs for one status-frame decision.
struct StatusInputs {
  const State &state;
  WifiState wifi = WifiState::Disconnected;
  uint32_t nowMs = 0;
  bool stale = false;
  bool booting = false;
  uint32_t activityAgeMs = UINT32_MAX;
  bool dashboardConnected = false;
};

/// Select the frame for the current state. `stale` means the control snapshot
/// has stopped advancing; `booting` covers the first 600 ms; `activityAgeMs`
/// is the age of the most recent command/API action; `dashboardConnected`
/// means at least one SSE dashboard client is attached. The LED driver applies
/// the global brightness cap.
LedFrame statusFrame(const StatusInputs &inputs);

}  // namespace core
