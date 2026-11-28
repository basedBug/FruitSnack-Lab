// Host shadow for src/platform/logger.h. The real logger writes to a ring
// and mirrors to USB/UART; the shadow captures formatted lines in a vector
// so tests can assert WHAT was announced (fault transitions, refusals).
// Where lines physically go is firmware-only behavior, deliberately not
// mirrored here.
#pragma once

#include <Arduino.h>
#include <stdarg.h>
#include <stdint.h>

#include <cstdio>
#include <string>
#include <vector>

#include "config/config.h"

enum class LogLevel : uint8_t { Info = 0, Warn = 1, Error = 2 };

struct LogLine {
  uint32_t seq = 0;
  uint32_t tsMs = 0;
  LogLevel level = LogLevel::Info;
  char text[LOG_LINE_LENGTH] = {0};
};

inline const char *logLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::Info:
      return "info";
    case LogLevel::Warn:
      return "warn";
    case LogLevel::Error:
      return "error";
  }
  return "info";
}

struct MockLogEntry {
  LogLevel level;
  std::string text;
};

inline std::vector<MockLogEntry> g_mockLog;

class Logger {
 public:
  void info(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
  void warn(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
  void error(const char *fmt, ...) __attribute__((format(printf, 2, 3)));

 private:
  static void capture(LogLevel level, const char *fmt, va_list args) {
    char text[LOG_LINE_LENGTH];
    vsnprintf(text, sizeof(text), fmt, args);
    g_mockLog.push_back({level, text});
  }
};

inline void Logger::info(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  capture(LogLevel::Info, fmt, args);
  va_end(args);
}

inline void Logger::warn(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  capture(LogLevel::Warn, fmt, args);
  va_end(args);
}

inline void Logger::error(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  capture(LogLevel::Error, fmt, args);
  va_end(args);
}

inline Logger gLogger;
