#include "app/command_router.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "app/config.h"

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

float clampf(float value, float low, float high) {
  return value < low ? low : (value > high ? high : value);
}

void copyText(char *dst, size_t capacity, const char *src) {
  if (capacity == 0) return;
  if (src == nullptr) {
    dst[0] = '\0';
    return;
  }
  strlcpy(dst, src, capacity);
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

  reply.ok = false;
  reply.text = "unknown command; try 'help'";
  return reply;
}

bool CommandRouter::enqueue(const Command &command) {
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
           "output=%.1f %% duty=%.0f heater=%s pwm=%s\n"
           "sensor=%s adc=%.0f mV raw=%u resistance=%.0f ohm\n"
           "loop=%.0f Hz wifi=%s ip=%s rssi=%d",
           core::modeName(state.mode), core::phaseName(state.phase),
           core::faultName(state.fault), state.temperatureC,
           state.temperatureRawC, state.setpointC, state.outputPct, state.duty,
           state.heaterOn ? "on" : "off", state.pwmReady ? "ready" : "detached",
           core::sensorStatusName(state.sensor.status), state.sensor.adcMillivolts,
           static_cast<unsigned>(state.sensor.adcRaw), state.sensor.resistanceOhms,
           static_cast<double>(state.loopHz), core::wifiStateName(state.wifiState),
           state.ipAddress, static_cast<int>(state.wifiRssi));
  reply.text = buffer;
  return reply;
}

CommandReply CommandRouter::cmdSet(const String *args, int count) {
  CommandReply reply;
  if (count < 2) {
    reply.ok = false;
    reply.text = "usage: set <celsius>";
    return reply;
  }
  float value = 0.0f;
  if (!parseFloat(args[1], value)) {
    reply.ok = false;
    reply.text = "invalid temperature";
    return reply;
  }
  const core::State state = stateProvider_();
  value = clampf(value, core::kMinSetpointC, state.maxTemperatureC);

  Command command;
  command.type = Command::Type::SetSetpoint;
  command.value = value;
  if (!enqueue(command)) {
    reply.ok = false;
    reply.text = "command queue full";
    return reply;
  }

  core::Settings settings = settings_->current();
  settings.setpointC = value;
  settings_->update(settings);
  reply.text = "setpoint = " + String(value, 2) + " C";
  return reply;
}

CommandReply CommandRouter::cmdMode(const String *args, int count) {
  CommandReply reply;
  if (count < 2) {
    reply.ok = false;
    reply.text = "usage: mode off|pid|manual";
    return reply;
  }
  String name = args[1];
  name.toLowerCase();
  core::Mode mode = core::Mode::Off;
  if (!core::modeFromName(name.c_str(), mode)) {
    reply.ok = false;
    reply.text = "unknown mode";
    return reply;
  }
  const core::State state = stateProvider_();
  if (mode != core::Mode::Off && state.fault != core::FaultReason::None) {
    reply.ok = false;
    reply.text = String("mode refused: ") + core::faultName(state.fault);
    return reply;
  }
  if (mode != core::Mode::Off && !state.pwmReady) {
    reply.ok = false;
    reply.text = "mode refused: pwm output is not ready";
    return reply;
  }

  Command command;
  command.type = Command::Type::SetMode;
  command.mode = mode;
  if (!enqueue(command)) {
    reply.ok = false;
    reply.text = "command queue full";
    return reply;
  }
  reply.text = String("mode = ") + core::modeName(mode);
  return reply;
}

CommandReply CommandRouter::cmdManual(const String *args, int count) {
  CommandReply reply;
  if (count < 2) {
    reply.ok = false;
    reply.text = "usage: manual <0..100>";
    return reply;
  }
  float value = 0.0f;
  if (!parseFloat(args[1], value)) {
    reply.ok = false;
    reply.text = "invalid duty";
    return reply;
  }
  value = clampf(value, 0.0f, 100.0f);

  Command command;
  command.type = Command::Type::SetManualDuty;
  command.value = value;
  if (!enqueue(command)) {
    reply.ok = false;
    reply.text = "command queue full";
    return reply;
  }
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
  if (count < 4) {
    reply.ok = false;
    reply.text = "usage: pid <kp> <ki> <kd>";
    return reply;
  }
  float kp = 0.0f;
  float ki = 0.0f;
  float kd = 0.0f;
  if (!parseFloat(args[1], kp) || !parseFloat(args[2], ki) ||
      !parseFloat(args[3], kd) || kp < 0.0f || ki < 0.0f || kd < 0.0f) {
    reply.ok = false;
    reply.text = "invalid gains";
    return reply;
  }

  settings.gains.kp = kp;
  settings.gains.ki = ki;
  settings.gains.kd = kd;
  core::sanitizeSettings(settings);

  Command command;
  command.type = Command::Type::SetGains;
  command.gains = settings.gains;
  if (!enqueue(command)) {
    reply.ok = false;
    reply.text = "command queue full";
    return reply;
  }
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
    reply.ok = false;
    reply.text = "usage: config set <key> <value>";
    return reply;
  }

  String key = args[2];
  key.toLowerCase();
  const String value = args[3];

  if (key == "hostname") {
    copyText(settings.hostname, sizeof(settings.hostname), value.c_str());
  } else {
    float numeric = 0.0f;
    if (!parseFloat(value, numeric)) {
      reply.ok = false;
      reply.text = "invalid number";
      return reply;
    }
    if (key == "setpoint") settings.setpointC = numeric;
    else if (key == "max") settings.maxTemperatureC = numeric;
    else if (key == "limit") settings.outputLimitPct = numeric;
    else if (key == "offset") settings.sensorOffsetC = numeric;
    else if (key == "pullup") settings.ntcPullupOhms = numeric;
    else if (key == "kp") settings.gains.kp = numeric;
    else if (key == "ki") settings.gains.ki = numeric;
    else if (key == "kd") settings.gains.kd = numeric;
    else {
      reply.ok = false;
      reply.text = "unknown config key";
      return reply;
    }
  }

  core::sanitizeSettings(settings);

  // Keep live gains when this change is unrelated to tuning. They are only
  // persisted through an explicit gains save or the `save` command.
  const bool gainKey = key == "kp" || key == "ki" || key == "kd";
  core::Settings applied = settings;
  if (!gainKey && stateProvider_) applied.gains = stateProvider_().gains;

  Command command;
  command.type = Command::Type::ApplySettings;
  command.settings = applied;
  if (!enqueue(command)) {
    reply.ok = false;
    reply.text = "command queue full";
    return reply;
  }
  settings_->update(settings);
  reply.text = "config updated";
  return reply;
}

CommandReply CommandRouter::cmdSensor(const String *, int) {
  CommandReply reply;
  const core::State state = stateProvider_();
  char buffer[220];
  snprintf(buffer, sizeof(buffer),
           "status=%s temp=%.2f raw=%.2f adc=%.0f mV raw=%u resistance=%.0f ohm\n"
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
  Command command;
  command.type = Command::Type::ClearTelemetry;
  if (!enqueue(command)) {
    reply.ok = false;
    reply.text = "command queue full";
    return reply;
  }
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
             core::wifiStateName(state.wifiState), state.ipAddress,
             state.hostname, wifi_->ssid().c_str(),
             static_cast<int>(state.wifiRssi));
    reply.text = buffer;
    return reply;
  }
  if (args[1] == "set") {
    if (count < 3) {
      reply.ok = false;
      reply.text = "usage: wifi set <ssid> [password]";
      return reply;
    }
    core::Settings settings = settings_->current();
    copyText(settings.wifiSsid, sizeof(settings.wifiSsid), args[2].c_str());
    copyText(settings.wifiPassword, sizeof(settings.wifiPassword),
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
  reply.ok = false;
  reply.text = "usage: wifi status|set|clear|reconnect";
  return reply;
}

CommandReply CommandRouter::cmdInfo(const String *, int) {
  CommandReply reply;
  const core::State state = stateProvider_();
  char buffer[260];
  snprintf(buffer, sizeof(buffer),
           "%s %s\nchip=%s heap=%u min=%u flash=%u psram=%u\n"
           "uptime=%lu ms ip=%s host=%s wifi=%s rssi=%d",
           FW_NAME, FW_VERSION, ESP.getChipModel(),
           static_cast<unsigned>(state.freeHeap),
           static_cast<unsigned>(state.minFreeHeap),
           static_cast<unsigned>(ESP.getFlashChipSize()),
           static_cast<unsigned>(ESP.getPsramSize()),
           static_cast<unsigned long>(state.uptimeMs), state.ipAddress,
           state.hostname, core::wifiStateName(state.wifiState),
           static_cast<int>(state.wifiRssi));
  reply.text = buffer;
  return reply;
}

CommandReply CommandRouter::cmdReboot(const String *, int) {
  CommandReply reply;
  reply.ok = restartHandler_ ? restartHandler_() : false;
  reply.text = reply.ok ? "rebooting" : "reboot failed";
  return reply;
}
