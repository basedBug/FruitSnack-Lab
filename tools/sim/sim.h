// Host UART telemetry simulator for the MATLAB tools.
//
// Writes two artifacts through the REAL lib/core frame formatters:
//   <outDir>/sim_ascii.txt   - 10 Hz lines, console-log lines interleaved
//   <outDir>/sim_binary.bin  - STX + 18-byte frames, one torn frame
//
// The point is byte fidelity: the MATLAB logger and the Simulink serial
// source are exercised against the same formatter code the firmware runs,
// not a re-implementation. Scenario physics are scripted curves - good
// enough for plots, filters and resync checks, not for plant modelling.
#pragma once

#include <stddef.h>

namespace sim {

struct Result {
  bool ok;
  size_t asciiLines;   // telemetry + noise lines written
  size_t wholeFrames;  // complete binary frames (excludes the torn one)
};

/// Writes the artifacts relative to the current working directory (the
/// project root when driven by `pio test -e native_sim`).
Result generate(const char *outDir);

}  // namespace sim
