// Host-only shim for the Arduino surface the native suites use.
//
// QuickPID.cpp needs micros() and the constrain macro. heater_controller.cpp
// adds millis(), the portMUX critical-section shims and String. api.cpp adds
// the ESP heap counters. Every mock owns its state as a C++17 inline variable
// so every binary that links the host objects sees one definition.
#pragma once

#include <stdint.h>

#include <string>

inline uint32_t g_mockMicros = 0;

inline uint32_t micros() { return g_mockMicros; }

#ifndef constrain
#define constrain(x, low, high) \
  ((x) < (low) ? (low) : ((x) > (high) ? (high) : (x)))
#endif

// Mock wall clock. heater_controller.cpp reads millis() once in begin().
inline uint32_t g_mockMillis = 0;

inline uint32_t millis() { return g_mockMillis; }

// FreeRTOS portMUX shims: the host suites are single-threaded, so the
// telemetry critical sections are no-ops (see docs: the races they guard
// are bench territory, not host-test territory).
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) \
  do {                           \
    (void)(mux);                 \
  } while (0)
#define portEXIT_CRITICAL(mux) \
  do {                         \
    (void)(mux);               \
  } while (0)

// Minimal std::string-backed Arduino String. Only the operations the host
// TUs use are provided: construction, concatenation and c_str(). A future
// use of anything else fails to compile rather than silently misbehaving.
class String {
 public:
  String() = default;
  String(const char *text) : value_(text ? text : "") {}

  String operator+(const String &other) const {
    return String((value_ + other.value_).c_str());
  }

  const char *c_str() const { return value_.c_str(); }

 private:
  std::string value_;
};

// Settable ESP heap counters for api.cpp's fillDiagnostics.
inline uint32_t g_mockFreeHeap = 0;
inline uint32_t g_mockMinFreeHeap = 0;
inline uint32_t g_mockMaxAllocHeap = 0;

struct EspClass {
  uint32_t getFreeHeap() const { return g_mockFreeHeap; }
  uint32_t getMinFreeHeap() const { return g_mockMinFreeHeap; }
  uint32_t getMaxAllocHeap() const { return g_mockMaxAllocHeap; }
};

inline EspClass ESP;
