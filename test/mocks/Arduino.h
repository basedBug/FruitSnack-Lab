// Host-only shim for the Arduino surface QuickPID.cpp uses: micros() and the
// constrain macro. Owns the mock clock as a C++17 inline variable so every
// binary that links QuickPID.o sees the definition.
#pragma once

#include <stdint.h>

inline uint32_t g_mockMicros = 0;

inline uint32_t micros() { return g_mockMicros; }

#ifndef constrain
#define constrain(x, low, high) \
  ((x) < (low) ? (low) : ((x) > (high) ? (high) : (x)))
#endif
