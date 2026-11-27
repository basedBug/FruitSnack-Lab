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
constexpr Rgb kYellow{190, 150, 0};
constexpr Rgb kMagenta{200, 0, 120};
constexpr Rgb kBlue{0, 80, 255};
constexpr Rgb kPurple{120, 0, 210};

constexpr uint32_t kActivityFlashMs = 200;
constexpr uint32_t kIdleBreathMs = 2400;
constexpr uint32_t kApBreathMs = 2000;
constexpr uint32_t kConnectingPulseMs = 1200;
constexpr uint32_t kWifiLostPeriodMs = 3000;

Rgb scaled(const Rgb &frame, float scale) {
  if (scale <= 0.0f) return kOff;
  if (scale > 1.0f) scale = 1.0f;
  return Rgb{
      static_cast<uint8_t>(frame.r * scale + 0.5f),
      static_cast<uint8_t>(frame.g * scale + 0.5f),
      static_cast<uint8_t>(frame.b * scale + 0.5f),
  };
}

bool blinkOn(uint32_t nowMs, uint32_t periodMs, uint32_t onMs) {
  if (periodMs == 0) return false;
  return (nowMs % periodMs) < onMs;
}

Rgb blink(uint32_t nowMs, uint32_t periodMs, uint32_t onMs, const Rgb &frame) {
  return blinkOn(nowMs, periodMs, onMs) ? frame : kOff;
}

/// Smooth triangle wave between minScale and 1.0. Used for breathing and
/// pulsing, including the heater-output pulse.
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

Rgb pulse(const Rgb &frame, uint32_t nowMs, uint32_t periodMs, float minScale) {
  return triangleWave(frame, nowMs, periodMs, minScale);
}

Rgb pulseAmber(uint32_t nowMs, float outputPct) {
  if (outputPct < 0.0f) outputPct = 0.0f;
  if (outputPct > 100.0f) outputPct = 100.0f;
  const uint32_t periodMs =
      2200 - static_cast<uint32_t>(1700.0f * outputPct / 100.0f);
  return triangleWave(kAmber, nowMs, periodMs, 0.15f);
}

Rgb activityFrame(uint32_t ageMs) {
  if (ageMs >= kActivityFlashMs) return kOff;
  const float scale = 1.0f - static_cast<float>(ageMs) / kActivityFlashMs;
  return scaled(kCyan, scale);
}

Rgb idleFrame(bool dashboardConnected, uint32_t nowMs) {
  return breathe(dashboardConnected ? kBlue : kGreen, nowMs, kIdleBreathMs);
}

Rgb faultFrame(const core::State &state, uint32_t nowMs) {
  switch (state.fault) {
    case core::FaultReason::Runaway:
      return blink(nowMs, 200, 100, kRed);
    case core::FaultReason::Overtemp:
      return ((nowMs / 250) % 2 == 0) ? kRed : kAmber;
    case core::FaultReason::PwmFailure:
      return blink(nowMs, 1000, 500, kMagenta);
    case core::FaultReason::SensorShort:
    case core::FaultReason::SensorOpen:
    case core::FaultReason::SensorRange:
      return blink(nowMs, 500, 250, kRed);
    case core::FaultReason::None:
      break;
  }
  return kOff;
}

Rgb thermalFrame(const core::State &state, uint32_t nowMs,
                 bool dashboardConnected) {
  if (state.phase == core::Phase::Fault) {
    return blink(nowMs, 500, 250, kRed);
  }
  if (state.mode == core::Mode::Off) return idleFrame(dashboardConnected, nowMs);
  if (state.mode == core::Mode::Manual) return kYellow;

  switch (state.phase) {
    case core::Phase::Heating:
      return state.outputPct > 0.01f
                 ? pulseAmber(nowMs, state.outputPct)
                 : idleFrame(dashboardConnected, nowMs);
    case core::Phase::AtSetpoint:
      return kGreen;
    case core::Phase::Cooling:
      return kCyan;
    case core::Phase::Idle:
    case core::Phase::Off:
    default:
      return idleFrame(dashboardConnected, nowMs);
  }
}

Rgb frameFor(const StatusLed::Inputs &inputs) {
  const core::State &state = inputs.state;
  const uint32_t nowMs = inputs.nowMs;

  if (inputs.stale) {
    return blink(nowMs, 100, 50, kWhite);
  }

  if (state.fault != core::FaultReason::None ||
      state.phase == core::Phase::Fault) {
    return faultFrame(state, nowMs);
  }

  if (inputs.booting) return kWhite;

  if (inputs.activityAgeMs < kActivityFlashMs) {
    return activityFrame(inputs.activityAgeMs);
  }

  if (inputs.wifi == core::WifiState::Ap) {
    return breathe(kPurple, nowMs, kApBreathMs);
  }
  if (inputs.wifi == core::WifiState::Connecting) {
    return pulse(kAmber, nowMs, kConnectingPulseMs, 0.2f);
  }

  Rgb base = thermalFrame(state, nowMs, inputs.dashboardConnected);
  if (inputs.wifi == core::WifiState::Disconnected &&
      (nowMs % kWifiLostPeriodMs) < 100) {
    return kBlue;
  }
  return base;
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
