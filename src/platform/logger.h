// Best-effort logger with a fixed history ring. Web and console consumers read
// the ring; the control task never calls into the web server.
#pragma once

#include <Arduino.h>
#include <stdarg.h>
#include <stdint.h>

#include "config/config.h"

enum class LogLevel : uint8_t { Debug = 0, Info = 1, Warn = 2, Error = 3 };

struct LogLine {
  uint32_t seq = 0;
  uint32_t tsMs = 0;
  LogLevel level = LogLevel::Info;
  char text[LOG_LINE_LENGTH] = {0};
};

const char *logLevelName(LogLevel level);

class Logger {
 public:
  Logger();
  ~Logger();

  Logger(const Logger &) = delete;
  Logger &operator=(const Logger &) = delete;

  void begin(Stream *usb, Stream *uart);
  void setUartEnabled(bool enabled);

  void log(LogLevel level, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
  void info(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
  void warn(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
  void error(const char *fmt, ...) __attribute__((format(printf, 2, 3)));

  /// Copy up to `max` records with seq > sinceSeq, oldest first.
  size_t recentSince(uint32_t sinceSeq, LogLine *out, size_t max) const;

 private:
  void vlog(LogLevel level, const char *fmt, va_list args);
  void writeRecord(LogLevel level, const char *text);

  Stream *usb_ = nullptr;
  Stream *uart_ = nullptr;
  bool uartEnabled_ = true;
  uint32_t nextSeq_ = 1;

  LogLine history_[LOG_HISTORY_SIZE]{};
  size_t head_ = 0;
  size_t count_ = 0;
  SemaphoreHandle_t mutex_ = nullptr;
};

extern Logger gLogger;
