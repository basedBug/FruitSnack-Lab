// Host-only stub for the small Adafruit_NeoPixel surface used by StatusLed.
// Native tests inspect `fakeNeoPixel`; firmware uses the real library.
#pragma once

#include <stdint.h>

#define NEO_GRB 0x52
#define NEO_KHZ800 0x0000

typedef uint16_t neoPixelType;

struct FakeNeoPixel {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  uint8_t brightness = 0;
  uint32_t shows = 0;
};

inline FakeNeoPixel fakeNeoPixel;

class Adafruit_NeoPixel {
 public:
  Adafruit_NeoPixel(uint16_t, int16_t, neoPixelType) {}

  bool begin() { return true; }

  void show() { ++fakeNeoPixel.shows; }

  void setPixelColor(uint16_t, uint8_t r, uint8_t g, uint8_t b) {
    fakeNeoPixel.r = r;
    fakeNeoPixel.g = g;
    fakeNeoPixel.b = b;
  }

  void setBrightness(uint8_t brightness) {
    fakeNeoPixel.brightness = brightness;
  }

  void clear() {
    fakeNeoPixel.r = 0;
    fakeNeoPixel.g = 0;
    fakeNeoPixel.b = 0;
  }

  uint16_t numPixels() const { return 1; }
};
