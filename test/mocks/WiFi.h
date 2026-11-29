// Host shadow for <WiFi.h>. The real wifi_service.cpp sees this fake
// WiFiClass: status, addresses and call results are settable globals, and
// every mode/begin/softAP call is counted. Nothing else about the ESP WiFi
// stack is mirrored — the service's own state machine is the test subject.
#pragma once

#include <stdint.h>

#include <Arduino.h>

enum wl_status_t {
  WL_IDLE_STATUS = 0,
  WL_NO_SSID_AVAIL = 1,
  WL_SCAN_COMPLETED = 2,
  WL_CONNECTED = 3,
  WL_CONNECT_FAILED = 4,
  WL_CONNECTION_LOST = 5,
  WL_DISCONNECTED = 6,
};

enum wifi_mode_t { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 };

class IPAddress {
 public:
  IPAddress() = default;
  IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
      : a_(a), b_(b), c_(c), d_(d) {}

  bool operator==(const IPAddress &other) const {
    return a_ == other.a_ && b_ == other.b_ && c_ == other.c_ &&
           d_ == other.d_;
  }
  bool operator!=(const IPAddress &other) const { return !(*this == other); }

  String toString() const {
    char text[16];
    snprintf(text, sizeof(text), "%u.%u.%u.%u", a_, b_, c_, d_);
    return String(text);
  }

 private:
  uint8_t a_ = 0, b_ = 0, c_ = 0, d_ = 0;
};

inline wl_status_t g_mockWifiStatus = WL_IDLE_STATUS;
inline wifi_mode_t g_mockWifiMode = WIFI_OFF;
inline uint32_t g_mockWifiBeginCalls = 0;
inline uint32_t g_mockDisconnects = 0;
inline uint32_t g_mockSoftApCalls = 0;
inline bool g_mockSoftApOk = true;
inline IPAddress g_mockLocalIp{192, 168, 1, 50};
inline IPAddress g_mockSoftApIp{192, 168, 4, 1};
inline const char *g_mockLiveSsid = "";
inline int32_t g_mockLiveRssi = 0;

class WiFiClass {
 public:
  void persistent(bool) {}
  void setAutoReconnect(bool) {}
  void mode(wifi_mode_t mode) { g_mockWifiMode = mode; }
  void setHostname(const char *) {}
  void begin(const char *ssid, const char *password) {
    (void)password;
    ++g_mockWifiBeginCalls;
    g_mockLiveSsid = ssid;
  }
  wl_status_t status() const { return g_mockWifiStatus; }
  String SSID() const { return String(g_mockLiveSsid); }
  int32_t RSSI() const { return g_mockLiveRssi; }
  IPAddress localIP() const { return g_mockLocalIp; }
  IPAddress softAPIP() const { return g_mockSoftApIp; }
  bool softAP(const char *) { ++g_mockSoftApCalls; return g_mockSoftApOk; }
  void softAPsetHostname(const char *) {}
  void disconnect(bool, bool) { ++g_mockDisconnects; }
};

inline WiFiClass WiFi;
