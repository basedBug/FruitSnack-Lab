// Host-safe text helpers shared by firmware and native tests.
#pragma once

#include <stddef.h>

namespace core {

/// Truncating copy that always NUL-terminates `dst`.
inline void copyText(char *dst, size_t capacity, const char *src) {
  if (capacity == 0) return;
  if (src == nullptr) {
    dst[0] = '\0';
    return;
  }
  size_t written = 0;
  while (src[written] != '\0' && written + 1 < capacity) {
    dst[written] = src[written];
    ++written;
  }
  dst[written] = '\0';
}

}  // namespace core
