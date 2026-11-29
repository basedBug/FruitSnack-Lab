#include "platform/status_led.h"

namespace {

struct Rgb {
  uint8_t r;
  uint8_t g;
  uint8_t b;
};

constexpr Rgb kOff{0, 0, 0};
constexpr Rgb kWhite{255, 255, 255};
constexpr Rgb kRed{255, 0, 0};
constexpr Rgb kAmber{255, 120, 0};
constexpr Rgb kGreen{0, 170, 55};
constexpr Rgb kCyan{0, 140, 190};
constexpr Rgb kBlue{0, 80, 255};
constexpr Rgb kPurple{120, 0, 210};

// Every dynamic state is a breath at the same gentle floor; the tempo tracks
// urgency (fault fastest, idle calmest). Only boot is solid, and the LED
// never hard-blinks.
constexpr uint32_t kFaultBreathMs = 1200;
constexpr uint32_t kAtTargetBreathMs = 2400;
constexpr uint32_t kDrivingBreathMs = 2000;
constexpr uint32_t kConnectingBreathMs = 2000;
constexpr uint32_t kNoNetworkBreathMs = 1600;
constexpr uint32_t kIdleBreathMs = 3000;

Rgb scaled(const Rgb &frame, float scale) {
  if (scale <= 0.0f) return kOff;
  if (scale > 1.0f) scale = 1.0f;
  return Rgb{
      static_cast<uint8_t>(frame.r * scale + 0.5f),
      static_cast<uint8_t>(frame.g * scale + 0.5f),
      static_cast<uint8_t>(frame.b * scale + 0.5f),
  };
}

/// Smooth triangle wave between minScale and 1.0.
Rgb triangleWave(const Rgb &frame, uint32_t nowMs, uint32_t periodMs,
                 float minScale) {
  if (periodMs < 2) return scaled(frame, minScale);
  const uint32_t phase = nowMs % periodMs;
  const uint32_t half = periodMs / 2;
  const float triangle =
      phase < half
          ? static_cast<float>(phase) / static_cast<float>(half)
          : 1.0f - static_cast<float>(phase - half) /
                       static_cast<float>(periodMs - half);
  return scaled(frame, minScale + (1.0f - minScale) * triangle);
}

Rgb breathe(const Rgb &frame, uint32_t nowMs, uint32_t periodMs) {
  return triangleWave(frame, nowMs, periodMs, 0.25f);
}

// The status ladder. Every condition maps to one color and one pattern; the
// dashboard and console carry the details (which fault, which mode, exact
// temperature) — the LED only answers "is anything wrong, is it doing
// something, is it ready, is the network up".
Rgb frameFor(const StatusLed::Inputs &inputs) {
  const core::State &state = inputs.state;
  const uint32_t nowMs = inputs.nowMs;

  // Any fault, or a stalled control loop, is one red breath — the most
  // urgent tempo. The next branch cannot leave the LED dark.
  if (inputs.stale || state.fault != core::FaultReason::None ||
      state.phase == core::Phase::Fault) {
    return breathe(kRed, nowMs, kFaultBreathMs);
  }

  if (inputs.booting) return kWhite;

  // Ready: holding at setpoint breathes green, even while the PID trims.
  if (state.phase == core::Phase::AtSetpoint) {
    return breathe(kGreen, nowMs, kAtTargetBreathMs);
  }

  // Doing something: heater output in any mode.
  if (state.outputPct > 0.01f) {
    return breathe(kAmber, nowMs, kDrivingBreathMs);
  }

  if (inputs.wifi == core::WifiState::Connecting) {
    return breathe(kBlue, nowMs, kConnectingBreathMs);
  }

  // Setup AP and station retries both mean "no network yet".
  if (inputs.wifi == core::WifiState::Ap ||
      inputs.wifi == core::WifiState::Disconnected) {
    return breathe(kPurple, nowMs, kNoNetworkBreathMs);
  }

  // Idle with the network up: a cool color for a cool device.
  return breathe(kCyan, nowMs, kIdleBreathMs);
}

}  // namespace

bool StatusLed::begin() {
  ready_ = false;
  if (!strip_.begin()) return false;

  strip_.setBrightness(kBrightness);
  strip_.clear();
  strip_.show();
  lastColor_ = 0xFFFFFFFFu;
  ready_ = true;
  return true;
}

void StatusLed::update(const Inputs &inputs) {
  if (!ready_) return;

  const Rgb rgb = frameFor(inputs);
  const uint32_t color = (static_cast<uint32_t>(rgb.r) << 16) |
                         (static_cast<uint32_t>(rgb.g) << 8) | rgb.b;
  if (color == lastColor_) return;
  lastColor_ = color;

  for (uint16_t i = 0; i < strip_.numPixels(); ++i) {
    strip_.setPixelColor(i, rgb.r, rgb.g, rgb.b);
  }
  strip_.show();
}
