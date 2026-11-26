#include "core/telemetry.h"

namespace core {

void TelemetryRing::push(const Sample &sample) {
  buffer_[head_] = sample;
  head_ = (head_ + 1) % kTelemetryCapacity;
  if (count_ < kTelemetryCapacity) ++count_;
}

void TelemetryRing::clear() {
  head_ = 0;
  count_ = 0;
}

size_t TelemetryRing::copySince(uint32_t sinceMs, Sample *out, size_t max) const {
  if (out == nullptr || max == 0 || count_ == 0) return 0;

  const size_t first = (head_ + kTelemetryCapacity - count_) % kTelemetryCapacity;
  size_t written = 0;
  for (size_t i = 0; i < count_ && written < max; ++i) {
    const Sample &sample = buffer_[(first + i) % kTelemetryCapacity];
    if (sinceMs == 0 || sample.tMs > sinceMs) out[written++] = sample;
  }
  return written;
}

size_t TelemetryRing::copyRecent(Sample *out, size_t max) const {
  if (out == nullptr || max == 0 || count_ == 0) return 0;

  const size_t n = count_ < max ? count_ : max;
  const size_t first = (head_ + kTelemetryCapacity - n) % kTelemetryCapacity;
  for (size_t i = 0; i < n; ++i) {
    out[i] = buffer_[(first + i) % kTelemetryCapacity];
  }
  return n;
}

}  // namespace core
