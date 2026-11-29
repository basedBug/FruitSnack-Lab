// Fixed-size telemetry history. The ring is intentionally lock-free; the
// firmware wraps access in a short critical section.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "core/types.h"

namespace core {

class TelemetryRing {
 public:
  void push(const Sample &sample);
  void clear();

  size_t size() const { return count_; }
  size_t capacity() const { return kTelemetryCapacity; }

  /// Copy up to `max` samples newer than `sinceMs`, oldest first.
  size_t copySince(uint32_t sinceMs, Sample *out, size_t max) const;

  /// Copy the newest `max` samples, oldest first.
  size_t copyRecent(Sample *out, size_t max) const;

 private:
  Sample buffer_[kTelemetryCapacity]{};
  size_t head_ = 0;
  size_t count_ = 0;
};

}  // namespace core
