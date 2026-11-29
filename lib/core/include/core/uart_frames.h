// Byte-exact UART telemetry frames.
//
// The MATLAB logger and the Simulink serial source depend on both formats.
// Do not change these layouts without updating those tools.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace core {

/// `millis,temp,setpoint,duty\n`, duty is the commanded heater output in
/// percent (0-100), the same value as `control.output` in the REST state.
size_t formatAsciiTelemetry(char *out, size_t capacity, uint32_t uptimeMs,
                            float temperatureC, float setpointC, float dutyPct);

/// 0xAA 0x55 followed by four little-endian float32 values:
/// uptime seconds, temperature, setpoint, duty percent.
size_t formatBinaryTelemetry(uint8_t *out, size_t capacity, uint32_t uptimeMs,
                             float temperatureC, float setpointC,
                             float dutyPct);

constexpr size_t kBinaryTelemetrySize = 2 + 4 * sizeof(float);

}  // namespace core
