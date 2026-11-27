// Host-safe math helpers shared by firmware and native tests.
#pragma once

namespace core {

inline float clampf(float value, float low, float high) {
  return value < low ? low : (value > high ? high : value);
}

}  // namespace core
