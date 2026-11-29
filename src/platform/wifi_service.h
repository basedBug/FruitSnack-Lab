// Minimal WiFi station / setup-AP service.
#pragma once

#include <Arduino.h>

#include "config/config.h"
#include "core/types.h"

class WifiService {
 public:
  WifiService();
  ~WifiService();

  void begin(const core::Settings &settings);
  void loop(uint32_t nowMs);
  void applySettings(const core::Settings &settings);

  void requestReconnect();

  core::WifiState state() const { return state_; }
  String ipAddress() const;
  String hostname() const;
  String ssid() const;
  int32_t rssi() const;

 private:
  void startSta();
  void startAp();
  void reconnectNow();
  void markDisconnected(uint32_t nowMs);
  void scheduleRetry(uint32_t nowMs);
  void startMdns();
  void stopMdns();

  mutable SemaphoreHandle_t mutex_ = nullptr;
  String ssid_;
  String password_;
  String hostname_;
  core::WifiState state_ = core::WifiState::Disconnected;
  bool started_ = false;
  bool apMode_ = false;
  bool linkUp_ = false;
  bool connecting_ = false;
  bool mdnsStarted_ = false;
  volatile bool reconnectRequested_ = false;
  bool bootResolved_ = false;
  uint32_t attemptMs_ = 0;
  uint32_t retryAtMs_ = 0;
  uint32_t bootFallbackAtMs_ = 0;
  uint32_t backoffMs_ = WIFI_RETRY_INTERVAL_MS;
};
