#include "app/command_router.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "config/config.h"
#include "core/command.h"
#include "core/math.h"
#include "core/settings.h"
#include "core/text.h"

namespace {

const char *kHelp =
    "commands:\n"
    "  help                       show this list\n"
    "  status                     live state summary\n"
    "  set <c> | sp <c>           set setpoint\n"
    "  mode off|pid|manual        select control mode\n"
    "  manual <pct> | duty <pct>  open-loop duty\n"
    "  pid [kp ki kd]             show or apply PID gains\n"
    "  config                     show persisted settings\n"
    "  config set <key> <value>   update a setting\n"
    "  sensor                     ADC and NTC diagnostics\n"
    "  graph [n]                  recent telemetry CSV\n"
    "  clear                      clear telemetry history\n"
    "  save                       persist settings and active gains\n"
    "  wifi status|set|clear|reconnect\n"
    "  info                       firmware and network info\n"
    "  reboot                     restart the controller";

int splitArgs(const String &line, String *args, int maxArgs) {
  int count = 0;
  String current;
  current.reserve(64);
  bool quoted = false;

  for (size_t i = 0; i < line.length(); ++i) {
    const char c = line.charAt(i);
    if (c == '"') {
      quoted = !quoted;
      continue;
    }
    if (!quoted && isspace(static_cast<unsigned char>(c))) {
      if (current.length() > 0 && count < maxArgs) {
        args[count++] = current;
        current = "";
      }
      continue;
    }
    current += c;
  }
  if (current.length() > 0 && count < maxArgs) args[count++] = current;
  return count;
}

bool parseFloat(const String &text, float &out) {
  if (text.isEmpty()) return false;
  const char *start = text.c_str();
  char *end = nullptr;
  const double value = strtod(start, &end);
  if (end == start || *end != '\0' || !std::isfinite(value)) return false;
  out = static_cast<float>(value);
  return true;
}

CommandReply fail(const String &text) {
  CommandReply reply;
  reply.ok = false;
  reply.text = text;
  return reply;
}

}  // namespace

const CommandRouter::Entry CommandRouter::kCommands[] = {
    {"help", &CommandRouter::cmdHelp},
    {"status", &CommandRouter::cmdStatus},
    {"set", &CommandRouter::cmdSet},
    {"sp", &CommandRouter::cmdSet},
    {"mode", &CommandRouter::cmdMode},
    {"manual", &CommandRouter::cmdManual},
    {"duty", &CommandRouter::cmdManual},
    {"pid", &CommandRouter::cmdPid},
    {"config", &CommandRouter::cmdConfig},
    {"sensor", &CommandRouter::cmdSensor},
    {"graph", &CommandRouter::cmdGraph},
    {"clear", &CommandRouter::cmdClear},
    {"save", &CommandRouter::cmdSave},
    {"wifi", &CommandRouter::cmdWifi},
    {"info", &CommandRouter::cmdInfo},
    {"reboot", &CommandRouter::cmdReboot},
};

const size_t CommandRouter::kCommandCount =
    sizeof(CommandRouter::kCommands) / sizeof(CommandRouter::kCommands[0]);

void CommandRouter::begin(SettingsStore &settings, WifiService &wifi,
                          QueueHandle_t commandQueue, StateProvider stateProvider,
                          TelemetryProvider telemetryProvider,
                          RestartHandler restartHandler) {
  settings_ = &settings;
  wifi_ = &wifi;
  queue_ = commandQueue;
  stateProvider_ = std::move(stateProvider);
  telemetryProvider_ = std::move(telemetryProvider);
  restartHandler_ = std::move(restartHandler);
}

CommandReply CommandRouter::execute(const String &line) {
  CommandReply reply;
  String args[8];
  const int count = splitArgs(line, args, 8);
  if (count == 0) return reply;

  String command = args[0];
  command.toLowerCase();
  for (size_t i = 0; i < kCommandCount; ++i) {
    if (command == kCommands[i].name) {
      return (this->*kCommands[i].handler)(args, count);
    }
  }

  return fail("unknown command; try 'help'");
}

bool CommandRouter::enqueue(const core::Command &command) {
  if (queue_ == nullptr) return false;
  return xQueueSend(queue_, &command, 0) == pdTRUE;
}

CommandReply CommandRouter::cmdHelp(const String *, int) {
  CommandReply reply;
  reply.text = kHelp;
  return reply;
}

CommandReply CommandRouter::cmdStatus(const String *, int) {
  CommandReply reply;
  const core::State state = stateProvider_();
  char buffer[320];
  snprintf(buffer, sizeof(buffer),
           "mode=%s phase=%s fault=%s\ntemp=%.2f C raw=%.2f C set=%.2f C\n"
           "output=%.1f %% heater=%s pwm=%s\n"
           "sensor=%s adc=%.0f mV counts=%u resistance=%.0f ohm\n"
           "loop=%.0f Hz wifi=%s ip=%s rssi=%d",
           core::modeName(state.mode), core::phaseName(state.phase),
           core::faultName(state.fault), state.temperatureC,
           state.temperatureRawC, state.setpointC, state.outputPct,
           state.heaterOn ? "on" : "off", state.pwmReady ? "ready" : "detached",
           core::sensorStatusName(state.sensor.status), state.sensor.adcMillivolts,
           static_cast<unsigned>(state.sensor.adcRaw), state.sensor.resistanceOhms,
           static_cast<double>(state.loopHz),
           core::wifiStateName(state.diagnostics.wifiState),
           state.diagnostics.ipAddress,
           static_cast<int>(state.diagnostics.wifiRssi));
  reply.text = buffer;
  return reply;
}

CommandReply CommandRouter::cmdSet(const String *args, int count) {
  CommandReply reply;
  if (count < 2) return fail("usage: set <celsius>");
  float value = 0.0f;
  if (!parseFloat(args[1], value)) return fail("invalid temperature");
  const core::State state = stateProvider_();
  value = core::clampf(value, core::kMinSetpointC, state.maxTemperatureC);

  core::Command command;
  command.type = core::Command::Type::SetSetpoint;
  command.value = value;
  if (!enqueue(command)) return fail("command queue full");

  core::Settings settings = settings_->current();
  settings.setpointC = value;
  settings_->update(settings);
  reply.text = "setpoint = " + String(value, 2) + " C";
  return reply;
}

CommandReply CommandRouter::cmdMode(const String *args, int count) {
  CommandReply reply;
  if (count < 2) return fail("usage: mode off|pid|manual");
  String name = args[1];
  name.toLowerCase();
  core::Mode mode = core::Mode::Off;
  if (!core::modeFromName(name.c_str(), mode)) return fail("unknown mode");
  const core::State state = stateProvider_();
  if (mode != core::Mode::Off && state.fault != core::FaultReason::None) {
    return fail(String("mode refused: ") + core::faultName(state.fault));
  }
  if (mode != core::Mode::Off && !state.pwmReady) {
    return fail("mode refused: pwm output is not ready");
  }

  core::Command command;
  command.type = core::Command::Type::SetMode;
  command.mode = mode;
  if (!enqueue(command)) return fail("command queue full");
  reply.text = String("mode = ") + core::modeName(mode);
  return reply;
}

CommandReply CommandRouter::cmdManual(const String *args, int count) {
  CommandReply reply;
  if (count < 2) return fail("usage: manual <0..100>");
  float value = 0.0f;
  if (!parseFloat(args[1], value)) return fail("invalid duty");
  value = core::clampf(value, 0.0f, 100.0f);

  core::Command command;
  command.type = core::Command::Type::SetManualDuty;
  command.value = value;
  if (!enqueue(command)) return fail("command queue full");
  reply.text = "manual duty = " + String(value, 1) + " %";
  return reply;
}

CommandReply CommandRouter::cmdPid(const String *args, int count) {
  CommandReply reply;
  core::Settings settings = settings_->current();
  if (count == 1) {
    reply.text = "kp=" + String(settings.gains.kp, 4) + " ki=" +
                 String(settings.gains.ki, 4) + " kd=" +
                 String(settings.gains.kd, 4);
    return reply;
  }
  if (count < 4) return fail("usage: pid <kp> <ki> <kd>");
  float kp = 0.0f;
  float ki = 0.0f;
  float kd = 0.0f;
  if (!parseFloat(args[1], kp) || !parseFloat(args[2], ki) ||
      !parseFloat(args[3], kd) || kp < 0.0f || ki < 0.0f || kd < 0.0f) {
    return fail("invalid gains");
  }

  settings.gains.kp = kp;
  settings.gains.ki = ki;
  settings.gains.kd = kd;
  core::sanitizeSettings(settings);

  core::Command command;
  command.type = core::Command::Type::SetGains;
  command.gains = settings.gains;
  if (!enqueue(command)) return fail("command queue full");
  reply.text = "pid gains applied (not saved)";
  return reply;
}

CommandReply CommandRouter::cmdConfig(const String *args, int count) {
  CommandReply reply;
  core::Settings settings = settings_->current();
  if (count == 1) {
    char buffer[260];
    snprintf(buffer, sizeof(buffer),
             "hostname=%s wifiSsid=%s setpoint=%.2f max=%.2f limit=%.1f\n"
             "offset=%.2f pullup=%.0f kp=%.4f ki=%.4f kd=%.4f",
             settings.hostname, settings.wifiSsid, settings.setpointC,
             settings.maxTemperatureC, settings.outputLimitPct,
             settings.sensorOffsetC, settings.ntcPullupOhms, settings.gains.kp,
             settings.gains.ki, settings.gains.kd);
    reply.text = buffer;
    return reply;
  }
  if (count < 4 || args[1] != "set") {
    return fail("usage: config set <key> <value>");
  }

  String key = args[2];
  key.toLowerCase();
  const String value = args[3];

  if (key == "kp" || key == "ki" || key == "kd") {
    return fail("use 'pid <kp> <ki> <kd>' and 'save' to change gains");
  }

  if (key == "hostname") {
    core::copyText(settings.hostname, sizeof(settings.hostname), value.c_str());
  } else {
    float numeric = 0.0f;
    if (!parseFloat(value, numeric)) return fail("invalid number");
    if (key == "setpoint") settings.setpointC = numeric;
    else if (key == "max") settings.maxTemperatureC = numeric;
    else if (key == "limit") settings.outputLimitPct = numeric;
    else if (key == "offset") settings.sensorOffsetC = numeric;
    else if (key == "pullup") settings.ntcPullupOhms = numeric;
    else {
      return fail("unknown config key");
    }
  }

  core::sanitizeSettings(settings);

  // Gains change only through `pid` + `save`, so a config write must not
  // revert gains that were applied live but not persisted yet.
  core::Settings applied = settings;
  if (stateProvider_) applied.gains = stateProvider_().gains;

  core::Command command;
  command.type = core::Command::Type::ApplySettings;
  command.settings = applied;
  if (!enqueue(command)) return fail("command queue full");
  settings_->update(settings);
  reply.text = "config updated";
  return reply;
}

CommandReply CommandRouter::cmdSensor(const String *, int) {
  CommandReply reply;
  const core::State state = stateProvider_();
  char buffer[220];
  snprintf(buffer, sizeof(buffer),
           "status=%s temp=%.2f raw=%.2f adc=%.0f mV counts=%u resistance=%.0f ohm\n"
           "fault=%s pwm=%s",
           core::sensorStatusName(state.sensor.status), state.temperatureC,
           state.temperatureRawC, state.sensor.adcMillivolts,
           static_cast<unsigned>(state.sensor.adcRaw), state.sensor.resistanceOhms,
           core::faultName(state.fault), state.pwmReady ? "ready" : "detached");
  reply.text = buffer;
  return reply;
}

CommandReply CommandRouter::cmdGraph(const String *args, int count) {
  CommandReply reply;
  size_t limit = 20;
  if (count >= 2) {
    const long value = args[1].toInt();
    if (value > 0) limit = static_cast<size_t>(value);
  }
  if (limit > 60) limit = 60;

  core::Sample samples[60];
  const size_t n = telemetryProvider_ ? telemetryProvider_(samples, limit) : 0;
  String out;
  for (size_t i = 0; i < n; ++i) {
    out += String(samples[i].tMs) + "," + String(samples[i].temperatureC, 2) +
           "," + String(samples[i].setpointC, 2) + "," +
           String(samples[i].outputPct, 1) + "\n";
  }
  reply.text = out.length() > 0 ? out : "no samples";
  return reply;
}

CommandReply CommandRouter::cmdClear(const String *, int) {
  CommandReply reply;
  core::Command command;
  command.type = core::Command::Type::ClearTelemetry;
  if (!enqueue(command)) return fail("command queue full");
  reply.text = "telemetry cleared";
  return reply;
}

CommandReply CommandRouter::cmdSave(const String *, int) {
  CommandReply reply;
  core::Settings settings = settings_->current();
  if (stateProvider_) settings.gains = stateProvider_().gains;
  core::sanitizeSettings(settings);
  settings_->update(settings);
  reply.ok = settings_->saveNow();
  reply.text = reply.ok ? "settings saved" : "settings save failed";
  return reply;
}

CommandReply CommandRouter::cmdWifi(const String *args, int count) {
  CommandReply reply;
  if (count < 2 || args[1] == "status") {
    const core::State state = stateProvider_();
    char buffer[180];
    snprintf(buffer, sizeof(buffer), "state=%s ip=%s host=%s ssid=%s rssi=%d",
             core::wifiStateName(state.diagnostics.wifiState),
             state.diagnostics.ipAddress, state.diagnostics.hostname,
             wifi_->ssid().c_str(),
             static_cast<int>(state.diagnostics.wifiRssi));
    reply.text = buffer;
    return reply;
  }
  if (args[1] == "set") {
    if (count < 3) return fail("usage: wifi set <ssid> [password]");
    core::Settings settings = settings_->current();
    core::copyText(settings.wifiSsid, sizeof(settings.wifiSsid),
                   args[2].c_str());
    core::copyText(settings.wifiPassword, sizeof(settings.wifiPassword),
                   count >= 4 ? args[3].c_str() : "");
    settings_->update(settings);
    reply.text = "wifi credentials updated";
    return reply;
  }
  if (args[1] == "clear") {
    core::Settings settings = settings_->current();
    settings.wifiSsid[0] = '\0';
    settings.wifiPassword[0] = '\0';
    settings_->update(settings);
    reply.text = "wifi credentials cleared; setup AP will start";
    return reply;
  }
  if (args[1] == "reconnect") {
    wifi_->requestReconnect();
    reply.text = "wifi reconnect requested";
    return reply;
  }
  return fail("usage: wifi status|set|clear|reconnect");
}

CommandReply CommandRouter::cmdInfo(const String *, int) {
  CommandReply reply;
  const core::State state = stateProvider_();
  char buffer[260];
  snprintf(buffer, sizeof(buffer),
           "%s %s\nchip=%s heap=%u min=%u flash=%u psram=%u\n"
           "uptime=%lu ms ip=%s host=%s wifi=%s rssi=%d",
           FW_NAME, FW_VERSION, ESP.getChipModel(),
           static_cast<unsigned>(state.diagnostics.freeHeap),
           static_cast<unsigned>(state.diagnostics.minFreeHeap),
           static_cast<unsigned>(ESP.getFlashChipSize()),
           static_cast<unsigned>(ESP.getPsramSize()),
           static_cast<unsigned long>(state.uptimeMs), state.diagnostics.ipAddress,
           state.diagnostics.hostname,
           core::wifiStateName(state.diagnostics.wifiState),
           static_cast<int>(state.diagnostics.wifiRssi));
  reply.text = buffer;
  return reply;
}

CommandReply CommandRouter::cmdReboot(const String *, int) {
  CommandReply reply;
  reply.ok = restartHandler_ ? restartHandler_() : false;
  reply.text = reply.ok ? "rebooting" : "reboot failed";
  return reply;
}
