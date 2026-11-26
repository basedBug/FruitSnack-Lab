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

/// Select the frame for the current state. `stale` means the control snapshot
/// has stopped advancing. The LED driver applies the global brightness cap.
LedFrame statusFrame(const State &state, WifiState wifi, uint32_t nowMs,
                     bool stale);

}  // namespace core
