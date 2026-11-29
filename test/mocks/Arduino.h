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

// FreeRTOS semaphore shims. The host is single-threaded, so every take
// succeeds immediately; the mutex guards stay firmware concurrency
// territory. A "created" mutex is a non-null token so the guards run.
typedef void *SemaphoreHandle_t;
#define portMAX_DELAY 0xffffffffU
inline SemaphoreHandle_t xSemaphoreCreateMutex() {
  return reinterpret_cast<SemaphoreHandle_t>(1);
}
inline void vSemaphoreDelete(SemaphoreHandle_t) {}
inline int xSemaphoreTake(SemaphoreHandle_t, unsigned) { return 1; }
inline int xSemaphoreGive(SemaphoreHandle_t) { return 1; }

// Minimal Stream stand-in: the real platform headers name the type. Nothing
// in the host suites writes to a stream.
class Stream {
 public:
  virtual ~Stream() = default;
};

// Minimal std::string-backed Arduino String. Only the operations the host
// TUs use are provided: construction (text, integers, floats with decimal
// places), concatenation, comparison and the char-level helpers the console
// router needs. A future use of anything else fails to compile rather than
// silently misbehaving.
class String {
 public:
  String() = default;
  String(const char *text) : value_(text ? text : "") {}

  String(uint32_t value) {
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%lu", static_cast<unsigned long>(value));
    value_ = buffer;
  }

  String(double value, unsigned decimals) {
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%.*f", static_cast<int>(decimals),
             value);
    value_ = buffer;
  }

  String operator+(const String &other) const {
    return String((value_ + other.value_).c_str());
  }

  String &operator+=(char c) {
    value_ += c;
    return *this;
  }

  String &operator+=(const String &other) {
    value_ += other.value_;
    return *this;
  }

  String &operator+=(const char *text) {
    value_ += (text ? text : "");
    return *this;
  }

  bool operator==(const char *other) const {
    return value_ == (other ? other : "");
  }
  bool operator!=(const char *other) const { return !(*this == other); }
  bool operator==(const String &other) const { return value_ == other.value_; }
  bool operator!=(const String &other) const { return value_ != other.value_; }

  const char *c_str() const { return value_.c_str(); }
  size_t length() const { return value_.size(); }
  char charAt(size_t index) const {
    return index < value_.size() ? value_[index] : '\0';
  }
  bool isEmpty() const { return value_.empty(); }
  void reserve(size_t size) { value_.reserve(size); }
  void toLowerCase() {
    for (char &c : value_) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  }
  long toInt() const { return strtol(value_.c_str(), nullptr, 10); }

 private:
  std::string value_;
};

inline String operator+(const char *left, const String &right) {
  String result(left);
  result += right;
  return result;
}

// Settable ESP heap counters for api.cpp's fillDiagnostics, and the chip
// facts the console `info` command prints.
inline uint32_t g_mockFreeHeap = 0;
inline uint32_t g_mockMinFreeHeap = 0;
inline uint32_t g_mockMaxAllocHeap = 0;
inline const char *g_mockChipModel = "ESP32-S3";
inline uint32_t g_mockFlashChipSize = 8 * 1024 * 1024;
inline uint32_t g_mockPsramSize = 2 * 1024 * 1024;

inline uint32_t g_mockRestarts = 0;

struct EspClass {
  uint32_t getFreeHeap() const { return g_mockFreeHeap; }
  uint32_t getMinFreeHeap() const { return g_mockMinFreeHeap; }
  uint32_t getMaxAllocHeap() const { return g_mockMaxAllocHeap; }
  const char *getChipModel() const { return g_mockChipModel; }
  uint32_t getFlashChipSize() const { return g_mockFlashChipSize; }
  uint32_t getPsramSize() const { return g_mockPsramSize; }
  void restart() { ++g_mockRestarts; }
};

inline EspClass ESP;

// Host serial ports for app.cpp: begin()s are counted, nothing is read or
// written. SERIAL_8N1 is the only config the firmware passes.
#define SERIAL_8N1 0x800001c

inline uint32_t g_mockSerialBegins = 0;

class HardwareSerial : public Stream {
 public:
  void begin(uint32_t) { ++g_mockSerialBegins; }
  void begin(uint32_t, uint32_t, int8_t, int8_t) { ++g_mockSerialBegins; }
  void setRxBufferSize(int) {}
  void setTxBufferSize(int) {}
};

inline HardwareSerial Serial;
inline HardwareSerial Serial1;

inline void delay(uint32_t ms) { g_mockMillis += ms; }
