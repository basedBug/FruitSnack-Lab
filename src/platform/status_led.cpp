#include "platform/status_led.h"

#include "platform/logger.h"

void StatusLed::begin(uint8_t pin, uint16_t count, uint8_t brightness) {
  count_ = count;
  brightness_ = brightness;
  if (count_ == 0) {
    ready_ = false;
    return;
  }

  strip_.updateLength(count_);
  strip_.setPin(pin);
  strip_.updateType(NEO_GRB + NEO_KHZ800);
  if (!strip_.begin()) {
    gLogger.error("led: NeoPixel begin failed on GPIO%u",
                  static_cast<unsigned>(pin));
    ready_ = false;
    return;
  }
  strip_.setBrightness(brightness_);
  strip_.clear();
  strip_.show();
  ready_ = true;
  gLogger.info("led: WS2812 on GPIO%u, %u pixel(s), brightness %u",
               static_cast<unsigned>(pin), static_cast<unsigned>(count_),
               static_cast<unsigned>(brightness_));
}

void StatusLed::update(const core::LedFrame &frame) {
  if (!ready_) return;
  const uint32_t color = strip_.Color(frame.r, frame.g, frame.b);
  if (color == lastColor_) return;
  lastColor_ = color;
  for (uint16_t i = 0; i < count_; ++i) {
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
