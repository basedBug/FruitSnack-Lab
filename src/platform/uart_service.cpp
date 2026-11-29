#include "platform/uart_service.h"

#include "core/uart_frames.h"

void UartService::begin(Stream *uart, Logger *logger) {
  uart_ = uart;
  logger_ = logger;
  line_.reserve(220);
  lastTelemetryMs_ = millis() - core::kTelemetryPeriodMs;
  if (uart_ != nullptr) uart_->print("\nfruitsnack> ");
}

void UartService::setLineHandler(LineHandler handler) {
  handler_ = std::move(handler);
}

void UartService::loop(uint32_t nowMs, const core::State &state) {
  if (uart_ == nullptr) return;

  while (uart_->available() > 0) {
    const int c = uart_->read();

    if (c == 0x02) {  // STX: host scope wants binary telemetry.
      if (!binaryMode_) {
        binaryMode_ = true;
        if (logger_ != nullptr) logger_->setUartEnabled(false);
        line_ = "";
        lastTelemetryMs_ = nowMs - core::kTelemetryPeriodMs;
      }
      continue;
    }
    if (c == 0x03) {  // ETX: return to ASCII console and telemetry.
      if (binaryMode_) {
        binaryMode_ = false;
        if (logger_ != nullptr) logger_->setUartEnabled(true);
        line_ = "";
        uart_->print("\nfruitsnack> ");
      }
      continue;
    }
    if (binaryMode_) continue;

    if (c == '\n' || c == '\r') {
      if (c == '\n' && lastWasCr_) {
        lastWasCr_ = false;
        continue;
      }
      lastWasCr_ = (c == '\r');
      if (line_.length() > 0) {
        uart_->print("\n");
        executeLine();
        line_ = "";
      }
      uart_->print("fruitsnack> ");
    } else if (c >= 32 && c < 127) {
      lastWasCr_ = false;
      if (line_.length() < 200) {
        line_ += static_cast<char>(c);
        uart_->write(static_cast<uint8_t>(c));
      }
    }
  }

  if ((binaryMode_ || line_.length() == 0) &&
      nowMs - lastTelemetryMs_ >= core::kTelemetryPeriodMs) {
    lastTelemetryMs_ = nowMs;
    sendTelemetry(state);
  }
}

void UartService::sendTelemetry(const core::State &state) {
  if (uart_ == nullptr) return;

  if (binaryMode_) {
    uint8_t packet[core::kBinaryTelemetrySize];
    const size_t length = core::formatBinaryTelemetry(
        packet, sizeof(packet), state.uptimeMs, state.temperatureC,
        state.setpointC, state.outputPct);
    if (length > 0 && uart_->availableForWrite() >= static_cast<int>(length)) {
      uart_->write(packet, length);
    }
    return;
  }

  char line[80];
  const size_t length = core::formatAsciiTelemetry(
      line, sizeof(line), state.uptimeMs, state.temperatureC, state.setpointC,
      state.outputPct);
  if (length > 0 && uart_->availableForWrite() >= static_cast<int>(length)) {
    uart_->write(reinterpret_cast<const uint8_t *>(line), length);
  }
}

void UartService::executeLine() {
  if (!handler_) {
    if (uart_ != nullptr) uart_->println("no command handler");
    return;
  }
  String output;
  const bool ok = handler_(line_, output);
  if (uart_ == nullptr) return;
  if (output.length() > 0) {
    uart_->print(output);
    if (!output.endsWith("\n")) uart_->println();
  }
  if (!ok && output.length() == 0) uart_->println("error");
}
