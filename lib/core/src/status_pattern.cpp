#include "core/status_pattern.h"

#include "core/config.h"

namespace core {
namespace {

constexpr LedFrame kOff{0, 0, 0};
constexpr LedFrame kWhite{255, 255, 255};
constexpr LedFrame kRed{255, 0, 0};
constexpr LedFrame kAmber{255, 120, 0};
constexpr LedFrame kGreen{0, 170, 55};
constexpr LedFrame kDimGreen{0, 35, 10};
constexpr LedFrame kCyan{0, 140, 190};
constexpr LedFrame kYellow{190, 150, 0};
constexpr LedFrame kMagenta{200, 0, 120};
constexpr LedFrame kBlue{0, 80, 255};
constexpr LedFrame kPurple{120, 0, 210};

LedFrame scaled(const LedFrame &frame, float scale) {
  if (scale <= 0.0f) return kOff;
  if (scale > 1.0f) scale = 1.0f;
  return LedFrame{
      static_cast<uint8_t>(frame.r * scale + 0.5f),
      static_cast<uint8_t>(frame.g * scale + 0.5f),
      static_cast<uint8_t>(frame.b * scale + 0.5f),
  };
}

bool blinkOn(uint32_t nowMs, uint32_t periodMs, uint32_t onMs) {
  if (periodMs == 0) return false;
  return (nowMs % periodMs) < onMs;
}

LedFrame blink(uint32_t nowMs, uint32_t periodMs, uint32_t onMs,
               const LedFrame &frame) {
  return blinkOn(nowMs, periodMs, onMs) ? frame : kOff;
}

LedFrame pulseAmber(uint32_t nowMs, float outputPct) {
  if (outputPct < 0.0f) outputPct = 0.0f;
  if (outputPct > 100.0f) outputPct = 100.0f;
  const uint32_t periodMs =
      2200 - static_cast<uint32_t>(1700.0f * outputPct / 100.0f);
  const uint32_t half = periodMs / 2;
  const uint32_t phase = nowMs % periodMs;
  const float triangle = phase < half ? static_cast<float>(phase) / half
                                      : 1.0f - static_cast<float>(phase - half) / half;
  return scaled(kAmber, 0.15f + 0.85f * triangle);
}

LedFrame faultFrame(const State &state, uint32_t nowMs) {
  switch (state.fault) {
    case FaultReason::Runaway:
      return blink(nowMs, 200, 100, kRed);
    case FaultReason::Overtemp:
      return ((nowMs / 250) % 2 == 0) ? kRed : kAmber;
    case FaultReason::PwmFailure:
      return blink(nowMs, 1000, 500, kMagenta);
    case FaultReason::SensorShort:
    case FaultReason::SensorOpen:
    case FaultReason::SensorRange:
      return blink(nowMs, 500, 250, kRed);
    case FaultReason::None:
      break;
  }
  return kOff;
}

LedFrame thermalFrame(const State &state, uint32_t nowMs) {
  if (state.phase == Phase::Fault) {
    return blink(nowMs, 500, 250, kRed);
  }
  if (state.mode == Mode::Off) return kDimGreen;
  if (state.mode == Mode::Manual) return kYellow;

  switch (state.phase) {
    case Phase::Heating:
      return state.outputPct > 0.01f ? pulseAmber(nowMs, state.outputPct)
                                    : kDimGreen;
    case Phase::AtSetpoint:
      return kGreen;
    case Phase::Cooling:
      return kCyan;
    case Phase::Idle:
    case Phase::Off:
    default:
      return kDimGreen;
  }
}

}  // namespace

LedFrame statusFrame(const State &state, WifiState wifi, uint32_t nowMs,
                     bool stale) {
  if (stale) {
    return blink(nowMs, 100, 50, kWhite);
  }

  if (state.fault != FaultReason::None || state.phase == Phase::Fault) {
    return faultFrame(state, nowMs);
  }

  if (wifi == WifiState::Ap) {
    return blink(nowMs, 1000, 500, kPurple);
  }
  if (wifi == WifiState::Connecting) {
    return blink(nowMs, 1000, 500, kBlue);
  }

  LedFrame base = thermalFrame(state, nowMs);
  if (wifi == WifiState::Disconnected && (nowMs % 3000) < 100) {
    return kBlue;
  }
  return base;
}

}  // namespace core
