#include "core/uart_frames.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace core {

static_assert(sizeof(float) == 4, "telemetry frames require 32-bit floats");

size_t formatAsciiTelemetry(char *out, size_t capacity, uint32_t uptimeMs,
                            float temperatureC, float setpointC, float dutyPct) {
  if (out == nullptr || capacity == 0) return 0;
  const int written = std::snprintf(out, capacity, "%lu,%.2f,%.2f,%.2f\n",
                                    static_cast<unsigned long>(uptimeMs),
                                    static_cast<double>(temperatureC),
                                    static_cast<double>(setpointC),
                                    static_cast<double>(dutyPct));
  if (written <= 0 || static_cast<size_t>(written) >= capacity) return 0;
  return static_cast<size_t>(written);
}

size_t formatBinaryTelemetry(uint8_t *out, size_t capacity, uint32_t uptimeMs,
                             float temperatureC, float setpointC,
                             float dutyPct) {
  if (out == nullptr || capacity < kBinaryTelemetrySize) return 0;

  out[0] = 0xAA;
  out[1] = 0x55;
  const float values[4] = {
      static_cast<float>(uptimeMs) / 1000.0f,
      temperatureC,
      setpointC,
      dutyPct,
  };
  std::memcpy(out + 2, values, sizeof(values));
  return kBinaryTelemetrySize;
}

}  // namespace core
