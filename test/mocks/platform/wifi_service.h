// Host shadow for src/platform/wifi_service.h. api.cpp reads four facts
// from the service; the shadow serves them from settable globals. The real
// service's state machine (retry backoff, AP fallback, mDNS) is deliberately
// not mirrored: it is firmware-only behavior.
#pragma once

// See the note in the logger shadow: real-.cpp suites suppress the content
// so the implementation's own include of this file comes up empty.
#if !defined(PIO_TEST_SUPPRESS_PLATFORM_SHADOWS)

#include <stdint.h>

#include <Arduino.h>

#include "core/types.h"

inline core::WifiState g_mockWifiState = core::WifiState::Disconnected;
inline int32_t g_mockWifiRssi = 0;
inline const char *g_mockWifiIp = "";
inline const char *g_mockWifiHostname = "";
inline const char *g_mockWifiSsid = "";
inline uint32_t g_mockReconnectRequests = 0;

class WifiService {
 public:
  WifiService() = default;

  core::WifiState state() const { return g_mockWifiState; }
  String ipAddress() const { return String(g_mockWifiIp); }
  String hostname() const { return String(g_mockWifiHostname); }
  String ssid() const { return String(g_mockWifiSsid); }
  int32_t rssi() const { return g_mockWifiRssi; }

  void requestReconnect() { ++g_mockReconnectRequests; }
};

#endif  // !defined(PIO_TEST_SUPPRESS_PLATFORM_SHADOWS)
