// Byte-exact UART telemetry frames.
//
// The MATLAB logger and the Simulink serial source depend on both formats.
// Do not change these layouts without updating those tools.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace core {

/// `millis,temp,setpoint,duty\n`, duty is the raw LEDC count.
size_t formatAsciiTelemetry(char *out, size_t capacity, uint32_t uptimeMs,
                            float temperatureC, float setpointC, float duty);

/// 0xAA 0x55 followed by four little-endian float32 values:
/// uptime seconds, temperature, setpoint, duty.
size_t formatBinaryTelemetry(uint8_t *out, size_t capacity, uint32_t uptimeMs,
                             float temperatureC, float setpointC, float duty);

constexpr size_t kBinaryTelemetrySize = 2 + 4 * sizeof(float);

}  // namespace core
