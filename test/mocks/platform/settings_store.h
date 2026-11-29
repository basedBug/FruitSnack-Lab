// Host shadow for src/platform/settings_store.h. The router only reads,
// updates and saves; the double mirrors the real store's visible semantics
// (update sanitizes a copy and bumps the revision, saveNow persists or
// fails on demand) without NVS. The app-layer store itself stays firmware
// territory.
#pragma once

#include <stdint.h>

#include "core/settings.h"

class SettingsStore {
 public:
  SettingsStore() = default;

  bool begin() { return true; }
  bool mounted() const { return true; }

  core::Settings current() const { return current_; }
  uint32_t revision() const { return revision_; }

  void update(const core::Settings &settings) {
    core::Settings copy = settings;
    core::sanitizeSettings(copy);
    current_ = copy;
    ++revision_;
    dirty_ = true;
    ++updateCalls;
  }

  bool saveNow() {
    ++saveNowCalls;
    if (saveNowShouldFail) return false;
    dirty_ = false;
    return true;
  }

  void loop(uint32_t) {}

  core::Settings current_ = core::defaultSettings();
  uint32_t revision_ = 1;
  bool dirty_ = false;
  bool saveNowShouldFail = false;
  uint32_t updateCalls = 0;
  uint32_t saveNowCalls = 0;
};
