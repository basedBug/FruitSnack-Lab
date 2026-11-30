#include "sim.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "config/config.h"
#include "core/constants.h"
#include "core/uart_frames.h"

namespace sim {
namespace {

constexpr uint32_t kPeriodMs = core::kTelemetryPeriodMs;  // the stream cadence
constexpr uint32_t kDurationMs = 180000;
constexpr float kAmbientC = 24.0f;
constexpr float kSetpointC = 200.0f;
constexpr uint32_t kTornFrameIndex = 30;

// Deterministic noise so the artifacts are byte-reproducible.
float noise() {
  static uint32_t seed = 42;
  seed = seed * 1664525u + 1013904223u;
  return (static_cast<float>(seed >> 8) / 16777216.0f - 0.5f) * 0.3f;
}

struct Scenario {
  float tempC = kAmbientC;
  float setpointC = 0.0f;
  float dutyPct = 0.0f;

  void step(uint32_t tMs) {
    if (tMs < 20000) {
      // Idle: heater off, drifting at ambient.
      setpointC = 0.0f;
      dutyPct = 0.0f;
    } else if (tMs < 160000) {
      // Heat toward 200 C, then hold: full drive early, tapering as the
      // gap closes, settling where heating balances cooling.
      setpointC = kSetpointC;
      dutyPct = std::fmax(0.0f, std::fmin(100.0f,
          100.0f * (setpointC - tempC) / 60.0f + 12.0f));
    } else {
      // Cool back to ambient.
      setpointC = 0.0f;
      dutyPct = 0.0f;
    }

    // Simple first-order plant: ~3.2 C/s at full drive, cooling tau ~90 s.
    const float dt = static_cast<float>(kPeriodMs) / 1000.0f;
    tempC += dt * (dutyPct * 0.032f - (tempC - kAmbientC) * 0.011f);
    tempC += noise();
  }
};

// Console-style log lines exactly as the firmware mirror emits them on the
// same port. The MATLAB line filter must reject these.
const char *const kLogLines[] = {
    "[      30] I web: listening on fruitsnack.local",
    "[    2045] W wifi: reconnect requested",
    "[   10250] I settings saved",
};

}  // namespace

Result generate(const char *outDir) {
  Result result{false, 0, 0};
  const std::filesystem::path dir(outDir);
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);

  FILE *ascii = fopen((dir / "sim_ascii.txt").string().c_str(), "wb");
  FILE *binary = fopen((dir / "sim_binary.bin").string().c_str(), "wb");
  if (ascii == nullptr || binary == nullptr) {
    fprintf(stderr, "sim: cannot open output files in %s\n", outDir);
    if (ascii != nullptr) fclose(ascii);
    if (binary != nullptr) fclose(binary);
    return result;
  }

  // Binary mode opens with STX, exactly like the firmware console toggle.
  fputc(0x02, binary);

  // The boot log line reports the build-time wiring, like the firmware.
  char controlLine[80];
  snprintf(controlLine, sizeof(controlLine),
           "[      12] I control: ntc=GPIO%d heater=GPIO%d pwm=%luHz/%ubit",
           static_cast<int>(PIN_NTC), static_cast<int>(PIN_HEATER_PWM),
           static_cast<unsigned long>(HEATER_PWM_FREQ_HZ),
           static_cast<unsigned>(HEATER_PWM_BITS));

  Scenario scenario;
  uint32_t frameIndex = 0;

  for (uint32_t tMs = 0; tMs <= kDurationMs; tMs += kPeriodMs) {
    scenario.step(tMs);

    // ASCII stream: telemetry line every tick, a log line every ~2 s.
    char line[64];
    const size_t len = core::formatAsciiTelemetry(
        line, sizeof(line), tMs, scenario.tempC, scenario.setpointC,
        scenario.dutyPct);
    fwrite(line, 1, len, ascii);
    ++result.asciiLines;
    if (tMs % 2000 == 0) {
      const uint32_t slot = (tMs / 2000) % 4;
      fprintf(ascii, "%s\n", slot == 0 ? controlLine : kLogLines[slot - 1]);
      ++result.asciiLines;
    }
    // One truncated fragment ending in its own newline, as if a line was
    // cut mid-transfer and the rest was lost. Two fields, not four, so a
    // line-based reader must reject it.
    if (tMs == 30000) {
      fprintf(ascii, "30000,%.2f\n", scenario.tempC);
      ++result.asciiLines;
    }

    // Binary stream: 18-byte frames, one torn early so the scanner's
    // header resync is genuinely exercised.
    uint8_t frame[core::kBinaryTelemetrySize];
    const size_t frameLen = core::formatBinaryTelemetry(
        frame, sizeof(frame), tMs, scenario.tempC, scenario.setpointC,
        scenario.dutyPct);
    if (frameIndex == kTornFrameIndex) {
      fwrite(frame, 1, 7, binary);  // torn: first 7 bytes only
    } else {
      fwrite(frame, 1, frameLen, binary);
      ++result.wholeFrames;
    }
    ++frameIndex;
  }

  fclose(ascii);
  fclose(binary);
  result.ok = true;
  return result;
}

}  // namespace sim
