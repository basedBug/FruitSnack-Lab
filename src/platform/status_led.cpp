#include "platform/status_led.h"

#include "platform/logger.h"

void StatusLed::begin() {
  if (!strip_.begin()) {
    gLogger.error("led: NeoPixel begin failed on GPIO%d",
                  static_cast<int>(PIN_STATUS_LED));
    return;
  }

  strip_.setBrightness(STATUS_LED_BRIGHTNESS);
  strip_.clear();
  strip_.show();
  ready_ = true;
  gLogger.info("led: WS2812 on GPIO%d, %u pixel(s), brightness %u",
               static_cast<int>(PIN_STATUS_LED),
               static_cast<unsigned>(STATUS_LED_COUNT),
               static_cast<unsigned>(STATUS_LED_BRIGHTNESS));
}

void StatusLed::update(const core::LedFrame &frame) {
  if (!ready_) return;
  const uint32_t color = strip_.Color(frame.r, frame.g, frame.b);
  if (color == lastColor_) return;
  lastColor_ = color;
  for (uint16_t i = 0; i < strip_.numPixels(); ++i) {
    strip_.setPixelColor(i, frame.r, frame.g, frame.b);
  }
  strip_.show();
}

void StatusLed::off() {
  if (!ready_) return;
  if (lastColor_ == 0) return;
  lastColor_ = 0;
  strip_.clear();
  strip_.show();
}
