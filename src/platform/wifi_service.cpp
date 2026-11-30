#include "platform/wifi_service.h"

#include <ESPmDNS.h>
#include <WiFi.h>

#include "config/config.h"
#include "platform/logger.h"

WifiService::WifiService() {
  mutex_ = xSemaphoreCreateMutex();
}

WifiService::~WifiService() {
  if (mutex_ != nullptr) {
    vSemaphoreDelete(mutex_);
    mutex_ = nullptr;
  }
}

void WifiService::begin(const core::Settings &settings) {
  ssid_ = settings.wifiSsid;
  password_ = settings.wifiPassword;
  hostname_ = settings.hostname[0] != '\0' ? settings.hostname : MDNS_HOSTNAME;
  hostname_.toLowerCase();

  started_ = true;
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);

  if (ssid_.isEmpty()) {
    bootResolved_ = true;
    startAp();
  } else {
    // Boot-only fallback: if the stored network is still unreachable at the
    // boot fallback deadline, take over with the setup AP so the device stays
    // usable.
    bootFallbackAtMs_ = millis() + WIFI_FALLBACK_AP_AFTER_MS;
    startSta();
  }
}

void WifiService::startSta() {
  stopMdns();
  linkUp_ = false;
  connecting_ = true;
  apMode_ = false;
  state_ = core::WifiState::Connecting;
  attemptMs_ = millis();
  retryAtMs_ = attemptMs_ + WIFI_CONNECT_TIMEOUT_MS;
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(hostname_.c_str());
  WiFi.begin(ssid_.c_str(), password_.c_str());
  gLogger.info("wifi: connecting to \"%s\"", ssid_.c_str());
}

void WifiService::startAp() {
  stopMdns();
  linkUp_ = false;
  connecting_ = false;
  apMode_ = true;
  state_ = core::WifiState::Ap;
  WiFi.mode(WIFI_AP);
  WiFi.setHostname(hostname_.c_str());
  const bool ok = WiFi.softAP(WIFI_FALLBACK_AP_SSID);
  if (ok) {
    WiFi.softAPsetHostname(hostname_.c_str());
    retryAtMs_ = millis() + WIFI_AP_RETRY_INTERVAL_MS;
    gLogger.info("wifi: setup AP \"%s\" at http://%s/", WIFI_FALLBACK_AP_SSID,
                 WiFi.softAPIP().toString().c_str());
    // Publish the hostname on the AP too: joining the setup network and
    // typing fruitsnack.local is friendlier than memorizing 192.168.4.1.
    startMdns();
  } else {
    retryAtMs_ = millis() + WIFI_AP_RETRY_INTERVAL_MS;
    gLogger.error("wifi: setup AP failed to start, retrying");
  }
}

void WifiService::markDisconnected(uint32_t nowMs) {
  connecting_ = false;
  state_ = core::WifiState::Disconnected;
  scheduleRetry(nowMs);
}

void WifiService::scheduleRetry(uint32_t nowMs) {
  retryAtMs_ = nowMs + backoffMs_;
  uint32_t next = backoffMs_ * 2U;
  if (next < WIFI_RETRY_INTERVAL_MS) next = WIFI_RETRY_INTERVAL_MS;
  if (next > WIFI_MAX_RETRY_MS) next = WIFI_MAX_RETRY_MS;
  backoffMs_ = next;
}

void WifiService::loop(uint32_t nowMs) {
  if (!started_) return;

  if (reconnectRequested_) {
    reconnectRequested_ = false;
    reconnectNow();
  }

  if (apMode_) {
    if (nowMs >= retryAtMs_) {
      retryAtMs_ = nowMs + WIFI_AP_RETRY_INTERVAL_MS;
      if (WiFi.softAPIP() == IPAddress(0, 0, 0, 0)) {
        gLogger.warn("wifi: setup AP is not running, retrying");
        startAp();
      }
    }
    return;
  }

  if (ssid_.isEmpty()) {
    if (nowMs >= retryAtMs_) startAp();
    return;
  }

  const wl_status_t status = WiFi.status();
  if (status == WL_CONNECTED) {
    bootResolved_ = true;
    if (!linkUp_) {
      linkUp_ = true;
      connecting_ = false;
      backoffMs_ = WIFI_RETRY_INTERVAL_MS;
      state_ = core::WifiState::Connected;
      gLogger.info("wifi: connected ssid=\"%s\" ip=%s rssi=%d",
                   WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(),
                   static_cast<int>(WiFi.RSSI()));
      startMdns();
    }
    return;
  }

  if (!bootResolved_ && nowMs >= bootFallbackAtMs_) {
    // One-shot boot fallback. A mid-session link loss never lands here:
    // bootResolved_ is already true by then, so it keeps the plain retry
    // loop below.
    bootResolved_ = true;
    gLogger.warn("wifi: no connection within %u s, starting setup AP",
                 static_cast<unsigned>(WIFI_FALLBACK_AP_AFTER_MS / 1000));
    startAp();
    return;
  }

  if (linkUp_) {
    linkUp_ = false;
    stopMdns();
    gLogger.warn("wifi: link lost (status %d)", static_cast<int>(status));
    markDisconnected(nowMs);
    return;
  }

  if (connecting_) {
    if (status == WL_CONNECT_FAILED || status == WL_NO_SSID_AVAIL) {
      WiFi.disconnect(false, false);
      gLogger.warn("wifi: connection failed (status %d)",
                   static_cast<int>(status));
      markDisconnected(nowMs);
      return;
    }
    if (nowMs - attemptMs_ >= WIFI_CONNECT_TIMEOUT_MS) {
      WiFi.disconnect(false, false);
      gLogger.warn("wifi: connect timed out");
      markDisconnected(nowMs);
    }
    return;
  }

  if (nowMs >= retryAtMs_) {
    startSta();
  }
}

void WifiService::reconnectNow() {
  // apMode_ no longer implies "no credentials stored": it also covers the
  // boot fallback takeover. A reconnect must tear that AP down and retry.
  if (!started_ || ssid_.isEmpty()) return;
  gLogger.info("wifi: reconnect requested");
  linkUp_ = false;
  connecting_ = false;
  stopMdns();
  backoffMs_ = WIFI_RETRY_INTERVAL_MS;
  WiFi.disconnect(false, false);
  startSta();
}

void WifiService::applySettings(const core::Settings &settings) {
  const String requestedHostname =
      settings.hostname[0] != '\0' ? String(settings.hostname) : String(MDNS_HOSTNAME);

  bool credentialsChanged = false;
  bool hostnameChanged = false;
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  credentialsChanged =
      ssid_ != String(settings.wifiSsid) || password_ != String(settings.wifiPassword);
  ssid_ = settings.wifiSsid;
  password_ = settings.wifiPassword;
  if (requestedHostname != hostname_) {
    hostname_ = requestedHostname;
    hostname_.toLowerCase();
    hostnameChanged = true;
  }
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);

  if (hostnameChanged) {
    WiFi.setHostname(hostname_.c_str());
    if (apMode_) WiFi.softAPsetHostname(hostname_.c_str());
    if (linkUp_) {
      stopMdns();
      startMdns();
    }
  }

  if (credentialsChanged) {
    if (ssid_.isEmpty()) {
      gLogger.info("wifi: credentials cleared, starting setup AP");
      startAp();
    } else {
      gLogger.info("wifi: credentials changed, reconnecting");
      reconnectNow();
    }
  }
}

void WifiService::startMdns() {
  if (mdnsStarted_) return;
  if (MDNS.begin(hostname_.c_str())) {
    MDNS.addService("http", "tcp", HTTP_PORT);
    MDNS.addServiceTxt("http", "tcp", "fw", FW_NAME);
    MDNS.addServiceTxt("http", "tcp", "version", FW_VERSION);
    mdnsStarted_ = true;
    gLogger.info("mdns: http://%s.local", hostname_.c_str());
  } else {
    gLogger.warn("mdns: start failed for %s.local", hostname_.c_str());
  }
}

void WifiService::stopMdns() {
  if (!mdnsStarted_) return;
  MDNS.end();
  mdnsStarted_ = false;
}

String WifiService::ipAddress() const {
  if (apMode_) return WiFi.softAPIP().toString();
  if (WiFi.status() == WL_CONNECTED) return WiFi.localIP().toString();
  return String();
}

String WifiService::hostname() const {
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  const String copy = hostname_;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  return copy;
}

String WifiService::ssid() const {
  if (WiFi.status() == WL_CONNECTED) return WiFi.SSID();
  if (mutex_ != nullptr) xSemaphoreTake(mutex_, portMAX_DELAY);
  const String copy = ssid_;
  if (mutex_ != nullptr) xSemaphoreGive(mutex_);
  return copy;
}

int32_t WifiService::rssi() const {
  return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
}

void WifiService::requestReconnect() {
  reconnectRequested_ = true;
}
