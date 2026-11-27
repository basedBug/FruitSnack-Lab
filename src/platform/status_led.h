// Status LED policy, patterns and the WS2812 driver.
#pragma once

#include <Adafruit_NeoPixel.h>
#include <stdint.h>

#include "app/config.h"
#include "core/types.h"

class StatusLed {
 public:
  /// Inputs for one status-frame decision.
  struct Inputs {
    const core::State &state;
    core::WifiState wifi = core::WifiState::Disconnected;
    uint32_t nowMs = 0;
    bool stale = false;
    bool booting = false;
    uint32_t activityAgeMs = UINT32_MAX;
    bool dashboardConnected = false;
  };

  static constexpr int16_t kPin = static_cast<int16_t>(PIN_STATUS_LED);
  static constexpr uint16_t kCount = 1;
  static constexpr uint8_t kBrightness = 32;

  bool begin();
  void update(const Inputs &inputs);

 private:
  // Use the (count, pin, type) constructor: on ESP-IDF 5 it calls espInit(),
  // which creates the mutex espShow() needs. The default constructor leaves
  // that mutex null, making show() a silent no-op.
  Adafruit_NeoPixel strip_{kCount, kPin, NEO_GRB + NEO_KHZ800};
  uint32_t lastColor_ = 0xFFFFFFFFu;
  bool ready_ = false;
};
