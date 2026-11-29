// Host shadow for src/net/web_server.h. The app composition root binds
// four callbacks into the server and pumps loop(); the shadow accepts the
// binding and counts it. The HTTP/SSE surface itself is firmware territory,
// deliberately absent: this file makes no fidelity claims beyond "begin
// was called with providers".
#pragma once

#include <functional>
#include <stdint.h>

#include "app/command_types.h"
#include "core/types.h"
#include "platform/logger.h"
#include "platform/settings_store.h"
#include "platform/wifi_service.h"

inline uint32_t g_mockWebBegins = 0;

class WebServer {
 public:
  void begin(SettingsStore &, WifiService &, Logger &,
             std::function<core::State()>,
             std::function<size_t(uint32_t, core::Sample *, size_t)>,
             std::function<CommandReply(const String &)>,
             std::function<bool(const core::Command &)>) {
    ++g_mockWebBegins;
  }

  void loop(uint32_t) {}
};
