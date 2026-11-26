#include "platform/logger.h"

#include <stdarg.h>
#include <stdio.h>

Logger gLogger;

namespace {

char levelChar(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return 'D';
    case LogLevel::Info: return 'I';
    case LogLevel::Warn: return 'W';
    case LogLevel::Error: return 'E';
  }
  return '?';
}

void writeBestEffort(Stream *stream, const char *line, size_t length) {
  if (stream == nullptr || line == nullptr || length == 0) return;
  if (stream->availableForWrite() < static_cast<int>(length)) return;
  stream->write(reinterpret_cast<const uint8_t *>(line), length);
}

}  // namespace

const char *logLevelName(LogLevel level) {
  switch (level) {
    case LogLevel::Debug: return "debug";
    case LogLevel::Info: return "info";
    case LogLevel::Warn: return "warn";
    case LogLevel::Error: return "error";
  }
  return "info";
}

Logger::Logger() {
  mutex_ = xSemaphoreCreateMutex();
}

Logger::~Logger() {
  if (mutex_ != nullptr) {
    vSemaphoreDelete(mutex_);
    mutex_ = nullptr;
  }
}

void Logger::begin(Stream *usb, Stream *uart) {
  usb_ = usb;
  uart_ = uart;
}

void Logger::setUartEnabled(bool enabled) {
  uartEnabled_ = enabled;
}

void Logger::log(LogLevel level, const char *fmt, ...) {
  if (fmt == nullptr) return;

  char text[LOG_LINE_LENGTH];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  text[sizeof(text) - 1] = '\0';
  writeRecord(level, text);
}

void Logger::info(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char text[LOG_LINE_LENGTH];
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  text[sizeof(text) - 1] = '\0';
  writeRecord(LogLevel::Info, text);
}

void Logger::warn(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char text[LOG_LINE_LENGTH];
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  text[sizeof(text) - 1] = '\0';
  writeRecord(LogLevel::Warn, text);
}

void Logger::error(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  char text[LOG_LINE_LENGTH];
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  text[sizeof(text) - 1] = '\0';
  writeRecord(LogLevel::Error, text);
}

void Logger::writeRecord(LogLevel level, const char *text) {
  const uint32_t now = millis();

  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  LogLine &line = history_[head_];
  line.seq = nextSeq_++;
  line.tsMs = now;
  line.level = level;
  strlcpy(line.text, text, sizeof(line.text));
  head_ = (head_ + 1) % LOG_HISTORY_SIZE;
  if (count_ < LOG_HISTORY_SIZE) ++count_;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);

  char serialLine[LOG_LINE_LENGTH + 32];
  const int written = snprintf(serialLine, sizeof(serialLine), "[%8lu] %c %s\n",
                               static_cast<unsigned long>(now),
                               levelChar(level), text);
  if (written <= 0 || static_cast<size_t>(written) >= sizeof(serialLine)) return;
  writeBestEffort(usb_, serialLine, static_cast<size_t>(written));
  if (uartEnabled_) writeBestEffort(uart_, serialLine, static_cast<size_t>(written));
}

size_t Logger::recentSince(uint32_t sinceSeq, LogLine *out, size_t max) const {
  if (out == nullptr || max == 0) return 0;

  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  const size_t first = (head_ + LOG_HISTORY_SIZE - count_) % LOG_HISTORY_SIZE;
  size_t written = 0;
  for (size_t i = 0; i < count_ && written < max; ++i) {
    const LogLine &line = history_[(first + i) % LOG_HISTORY_SIZE];
    if (line.seq > sinceSeq) out[written++] = line;
  }
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  return written;
}
