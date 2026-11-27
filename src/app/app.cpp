#include "app/app.h"

#include <cstring>

#include "app/config.h"
#include "net/api.h"
#include "platform/logger.h"

App gApp;

namespace {

void copyText(char *dst, size_t capacity, const char *src) {
  if (capacity == 0) return;
  if (src == nullptr) {
    dst[0] = '\0';
    return;
  }
  strlcpy(dst, src, capacity);
}

}  // namespace

void App::begin() {
  Serial.begin(UART_BAUD);
  Serial1.setRxBufferSize(1024);
  Serial1.setTxBufferSize(1024);
  Serial1.begin(UART_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);
  delay(50);

  gLogger.begin(&Serial, &Serial1);
  gLogger.info("");
  gLogger.info("%s %s starting", FW_NAME, FW_VERSION);

  settingsStore_.begin();
  core::Settings settings = settingsStore_.current();
  applyCompileTimeDefaults(settings);
  core::sanitizeSettings(settings);
  settingsStore_.update(settings);
  lastSettingsRevision_ = settingsStore_.revision();

  commandQueue_ = xQueueCreate(8, sizeof(Command));
  stateQueue_ = xQueueCreate(1, sizeof(core::State));
  if (commandQueue_ == nullptr || stateQueue_ == nullptr) {
    gLogger.error("fatal: control queues could not be created");
  }

  controller_.begin(settings, static_cast<uint8_t>(PIN_NTC),
                    static_cast<uint8_t>(PIN_HEATER_PWM), HEATER_PWM_FREQ_HZ,
                    HEATER_PWM_BITS);
  if (led_.begin()) {
    gLogger.info("led: WS2812 on GPIO%d, %u pixel(s), brightness %u",
                 static_cast<int>(StatusLed::kPin),
                 static_cast<unsigned>(StatusLed::kCount),
                 static_cast<unsigned>(StatusLed::kBrightness));
  } else {
    gLogger.error("led: NeoPixel begin failed on GPIO%d",
                  static_cast<int>(StatusLed::kPin));
  }
  wifi_.begin(settings);

  commands_.begin(
      settingsStore_, wifi_, commandQueue_, [this]() { return snapshot(); },
      [this](core::Sample *out, size_t max) {
        return controller_.copyTelemetryRecent(out, max);
      },
      [this]() { return scheduleRestart(); });

  uart_.begin(&Serial1, &gLogger);
  uart_.setLineHandler([this](const String &line, String &output) {
    markActivity();
    const CommandReply reply = commands_.execute(line);
    output = reply.text;
    return reply.ok;
  });

  web_.begin(
      settingsStore_, wifi_, gLogger, [this]() { return snapshot(); },
      [this](uint32_t since, core::Sample *out, size_t max) {
        return controller_.copyTelemetrySince(since, out, max);
      },
      [this](const String &command) {
        markActivity();
        return commands_.execute(command);
      },
      [this](const Command &command) { return enqueueCommand(command); });

  lastStateChangeMs_ = millis();
  lastLedMs_ = millis();

  const BaseType_t controlOk = xTaskCreatePinnedToCore(
      controlTaskEntry, "control", 8192, this, 3, nullptr, 1);
  const BaseType_t ioOk = xTaskCreatePinnedToCore(
      ioTaskEntry, "io", 12288, this, 2, nullptr, 0);

  if (controlOk != pdPASS) {
    gLogger.error("fatal: control task could not be created; the heater stays off");
  }
  if (ioOk != pdPASS) {
    gLogger.error("io task could not be created; console and web are dead");
  }

  gLogger.info("control loop %u ms, telemetry %u ms",
               static_cast<unsigned>(core::kControlPeriodMs),
               static_cast<unsigned>(core::kTelemetryPeriodMs));
  if (controlOk == pdPASS) gLogger.info("ready");
}

void App::controlTaskEntry(void *arg) {
  static_cast<App *>(arg)->runControl();
}

void App::ioTaskEntry(void *arg) {
  static_cast<App *>(arg)->runIo();
}

void App::runControl() {
  TickType_t lastWake = xTaskGetTickCount();
  for (;;) {
    if (commandQueue_ != nullptr) {
      Command command;
      while (xQueueReceive(commandQueue_, &command, 0) == pdTRUE) {
        controller_.handle(command);
      }
    }

    const uint32_t now = millis();
    controller_.update(now);
    const core::State state = controller_.state(now);
    if (stateQueue_ != nullptr) {
      xQueueOverwrite(stateQueue_, &state);
    }
    vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(core::kControlPeriodMs));
  }
}

void App::runIo() {
  for (;;) {
    const uint32_t now = millis();

    if (!bootLedStarted_) {
      bootLedStarted_ = true;
      bootLedStartMs_ = now;
    }

    settingsStore_.loop(now);
    const uint32_t revision = settingsStore_.revision();
    if (revision != lastSettingsRevision_) {
      lastSettingsRevision_ = revision;
      wifi_.applySettings(settingsStore_.current());
    }
    wifi_.loop(now);

    if (now - lastClientPollMs_ >= 500) {
      lastClientPollMs_ = now;
      dashboardClients_ = web_.clientCount();
    }

    core::State raw;
    const bool haveState =
        stateQueue_ != nullptr && xQueuePeek(stateQueue_, &raw, 0) == pdTRUE;
    if (!haveState) raw = core::State{};

    if (haveState && raw.seq != lastStateSeq_) {
      lastStateSeq_ = raw.seq;
      lastStateChangeMs_ = now;
    }
    const bool stale = now - lastStateChangeMs_ > 1000;

    uart_.loop(now, haveState ? raw : snapshot());

    if (now - lastLedMs_ >= 33) {
      lastLedMs_ = now;
      const uint32_t lastActivity =
          lastActivityMs_.load(std::memory_order_relaxed);
      const uint32_t activityAgeMs =
          lastActivity == 0 ? UINT32_MAX : now - lastActivity;
      const StatusLed::Inputs inputs{
          raw,
          wifi_.state(),
          now,
          stale,
          now - bootLedStartMs_ < 600,
          activityAgeMs,
          dashboardClients_ > 0,
      };
      led_.update(inputs);
    }

    web_.loop(now);
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

bool App::enqueueCommand(const Command &command) {
  markActivity();
  if (commandQueue_ == nullptr) return false;
  return xQueueSend(commandQueue_, &command, 0) == pdTRUE;
}

void App::markActivity() {
  lastActivityMs_.store(millis(), std::memory_order_relaxed);
}

core::State App::snapshot() {
  core::State state;
  if (stateQueue_ != nullptr && xQueuePeek(stateQueue_, &state, 0) != pdTRUE) {
    state = core::State{};
  }
  state.uptimeMs = millis();
  api::fillDiagnostics(state, wifi_);
  return state;
}

void App::applyCompileTimeDefaults(core::Settings &settings) {
  if (strlen(WIFI_SSID) > 0 && settings.wifiSsid[0] == '\0') {
    copyText(settings.wifiSsid, sizeof(settings.wifiSsid), WIFI_SSID);
  }
  if (strlen(WIFI_PASSWORD) > 0 && settings.wifiPassword[0] == '\0') {
    copyText(settings.wifiPassword, sizeof(settings.wifiPassword), WIFI_PASSWORD);
  }
  if (strlen(MDNS_HOSTNAME) > 0 &&
      (settings.hostname[0] == '\0' || strcmp(settings.hostname, "fruitsnack") == 0)) {
    copyText(settings.hostname, sizeof(settings.hostname), MDNS_HOSTNAME);
  }
}

bool App::scheduleRestart() {
  if (rebootPending_) return true;
  const BaseType_t created = xTaskCreate(
      [](void *) {
        vTaskDelay(pdMS_TO_TICKS(400));
        ESP.restart();
        vTaskDelete(nullptr);
      },
      "reboot", 2048, nullptr, 1, nullptr);
  rebootPending_ = created == pdPASS;
  return rebootPending_;
}
