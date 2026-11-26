// Versioned settings blob in NVS.
#pragma once

#include <Arduino.h>
#include <Preferences.h>

#include "core/settings.h"

class SettingsStore {
 public:
  SettingsStore();
  ~SettingsStore();

  SettingsStore(const SettingsStore &) = delete;
  SettingsStore &operator=(const SettingsStore &) = delete;

  bool begin();
  bool mounted() const { return mounted_; }

  core::Settings current() const;
  uint32_t revision() const;

  /// Update the in-memory settings and mark them dirty for a debounced save.
  void update(const core::Settings &settings);

  /// Persist the current settings immediately.
  bool saveNow();

  /// Save after a quiet period, called from the I/O task.
  void loop(uint32_t nowMs);

  void clear();

 private:
  Preferences preferences_;
  mutable SemaphoreHandle_t mutex_ = nullptr;
  core::Settings current_{};
  uint32_t revision_ = 1;
  bool mounted_ = false;
  bool dirty_ = false;
  uint32_t dirtySinceMs_ = 0;
};
