#include "platform/settings_store.h"

#include "app/config.h"
#include "platform/logger.h"

SettingsStore::SettingsStore() {
  mutex_ = xSemaphoreCreateMutex();
  current_ = core::defaultSettings();
}

SettingsStore::~SettingsStore() {
  if (mutex_ != nullptr) {
    vSemaphoreDelete(mutex_);
    mutex_ = nullptr;
  }
}

bool SettingsStore::begin() {
  mounted_ = preferences_.begin(SETTINGS_NAMESPACE, false);
  if (!mounted_) {
    gLogger.error("nvs: settings namespace could not be opened, using defaults");
    current_ = core::defaultSettings();
    return false;
  }

  core::Settings loaded;
  const size_t length = preferences_.getBytesLength(SETTINGS_KEY);
  if (length == sizeof(core::Settings) &&
      preferences_.getBytes(SETTINGS_KEY, &loaded, sizeof(loaded)) == sizeof(loaded)) {
    core::sanitizeSettings(loaded);
    current_ = loaded;
    gLogger.info("settings restored from NVS");
    return true;
  }

  current_ = core::defaultSettings();
  gLogger.info("settings using defaults (nothing stored yet)");
  return true;
}

core::Settings SettingsStore::current() const {
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  const core::Settings copy = current_;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  return copy;
}

uint32_t SettingsStore::revision() const {
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  const uint32_t value = revision_;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  return value;
}

void SettingsStore::update(const core::Settings &settings) {
  core::Settings copy = settings;
  core::sanitizeSettings(copy);
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  current_ = copy;
  ++revision_;
  dirty_ = true;
  dirtySinceMs_ = millis();
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
}

bool SettingsStore::saveNow() {
  if (!mounted_) return false;

  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  const size_t written =
      mounted_ ? preferences_.putBytes(SETTINGS_KEY, &current_, sizeof(current_)) : 0;
  const bool ok = written == sizeof(current_);
  if (ok) {
    dirty_ = false;
  } else {
    // Retry after another quiet period instead of hammering NVS every loop.
    dirtySinceMs_ = millis();
  }
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  if (ok) {
    gLogger.info("settings saved to NVS");
  } else {
    gLogger.error("settings save failed");
  }
  return ok;
}

void SettingsStore::loop(uint32_t nowMs) {
  bool shouldSave = false;
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  shouldSave = mounted_ && dirty_ && nowMs - dirtySinceMs_ >= 2000;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  if (shouldSave) {
    // saveNow() takes the mutex itself and clears dirty_ on success.
    saveNow();
  }
}

void SettingsStore::clear() {
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  if (mounted_) preferences_.remove(SETTINGS_KEY);
  current_ = core::defaultSettings();
  ++revision_;
  dirty_ = false;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  gLogger.info("settings cleared");
}
