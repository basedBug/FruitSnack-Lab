// WiFi boot-fallback suite.
//
// The real wifi_service.cpp is compiled INTO this test binary (renamed via
// macro so its WifiService symbols do not collide with the shadow used by
// the other suites). Per-suite binaries mean no other suite ever sees these
// symbols. Two consequences of including the real implementation:
//
//  1. Its own-directory quoted include resolves the REAL platform/logger.h,
//     never the test shadow. The Logger class below therefore has the real
//     layout, and the out-of-line pieces the service calls (ctor/dtor and
//     info/warn/error) are given host stand-ins that capture into a vector.
//     Those stand-ins live only in this binary; the router/api/heater code
//     that uses the shadow Logger is never executed here.
//  2. Its includes of <WiFi.h> and <ESPmDNS.h> resolve the test shadows,
//     whose status/address results are settable globals.

#include <unity.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "config/config.h"
#include "core/settings.h"
#include "core/text.h"

// Pull the real service header AND the real logger header into this TU by
// relative path BEFORE the implementation. The suppression switch makes the
// real .cpp's own quoted includes ("platform/wifi_service.h" and
// "platform/logger.h") resolve the shadow FILES empty, so the only
// WifiService and Logger definitions in this TU are the real ones.
//
// Logger is renamed like WifiService: the other objects on this binary's
// link line (heater_controller.o, api.o, ...) carry WEAK inline copies of
// the shadow's Logger methods, and the PE linker refuses strong-vs-weak
// duplicates of the same symbol. Distinct mangled names sidestep that
// entirely; the shadow copies remain in those objects, unreferenced.
#define PIO_TEST_SUPPRESS_PLATFORM_SHADOWS
#define Logger LoggerHost
#define gLogger gLoggerHost
#define WifiService WifiServiceReal
#include "../../../src/platform/logger.h"
#include "../../../src/platform/wifi_service.h"
#include "../../../src/platform/wifi_service.cpp"
#undef WifiService
#undef gLogger
#undef Logger
#undef PIO_TEST_SUPPRESS_PLATFORM_SHADOWS

// --- Host stand-ins for the real Logger -----------------------------------
// The real header declares the out-of-line pieces; the definitions normally
// live in logger.cpp (not compiled here). Provide host bodies that capture
// into a vector. They exist only in this binary; the router/api/heater code
// that uses the shadow Logger is linked but never executed.

namespace {

struct WifiLogEntry {
  LogLevel level;
  std::string text;
};

std::vector<WifiLogEntry> g_wifiLog;

void captureLog(LogLevel level, const char *fmt, va_list args) {
  char text[LOG_LINE_LENGTH];
  vsnprintf(text, sizeof(text), fmt, args);
  g_wifiLog.push_back({level, std::string(text)});
}

}  // namespace

LoggerHost::LoggerHost() {}
LoggerHost::~LoggerHost() {}

void LoggerHost::info(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  captureLog(LogLevel::Info, fmt, args);
  va_end(args);
}

void LoggerHost::warn(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  captureLog(LogLevel::Warn, fmt, args);
  va_end(args);
}

void LoggerHost::error(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  captureLog(LogLevel::Error, fmt, args);
  va_end(args);
}

LoggerHost gLoggerHost;

// --- Fixture ---------------------------------------------------------------

namespace {

// The service owns a FreeRTOS mutex (here a token pointer) and holds
// Strings; keep a stable storage block and placement-new per test.
alignas(WifiServiceReal) unsigned char g_wifiStorage[sizeof(WifiServiceReal)];
WifiServiceReal *g_wifi = nullptr;

core::Settings credSettings(const char *ssid) {
  core::Settings s = core::defaultSettings();
  core::copyText(s.hostname, sizeof(s.hostname), "fruitsnack");
  core::copyText(s.wifiSsid, sizeof(s.wifiSsid), ssid);
  core::copyText(s.wifiPassword, sizeof(s.wifiPassword), "hunter2");
  return s;
}

core::Settings emptySettings() {
  core::Settings s = core::defaultSettings();
  core::copyText(s.hostname, sizeof(s.hostname), "fruitsnack");
  return s;
}

void resetMocks() {
  g_mockMillis = 0;
  g_mockWifiStatus = WL_IDLE_STATUS;
  g_mockWifiMode = WIFI_OFF;
  g_mockWifiBeginCalls = 0;
  g_mockDisconnects = 0;
  g_mockSoftApCalls = 0;
  g_mockSoftApOk = true;
  g_mockSoftApIp = IPAddress(192, 168, 4, 1);
  g_mockLocalIp = IPAddress(192, 168, 1, 50);
  g_mockLiveSsid = "";
  g_mockLiveRssi = -54;
  g_mockMdnsBeginOk = true;
  g_mockMdnsBegins = 0;
  g_mockMdnsEnds = 0;
}

void advance(uint32_t ms) {
  g_mockMillis += ms;
  g_wifi->loop(g_mockMillis);
}

bool logHas(LogLevel level, const char *needle) {
  for (const WifiLogEntry &entry : g_wifiLog) {
    if (entry.level == level && strstr(entry.text.c_str(), needle) != nullptr) {
      return true;
    }
  }
  return false;
}

}  // namespace

void setUp() {
  if (g_wifi != nullptr) {
    g_wifi->~WifiServiceReal();
  }
  g_wifi = new (g_wifiStorage) WifiServiceReal();
  resetMocks();
  g_wifiLog.clear();
}

void tearDown() {}

// --- Tests -----------------------------------------------------------------

static void test_boot_connect_resolves_and_loss_keeps_retrying() {
  g_wifi->begin(credSettings("benchnet"));
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connecting, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_INT(WIFI_STA, g_mockWifiMode);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockWifiBeginCalls);

  g_mockWifiStatus = WL_CONNECTED;
  advance(30000);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connected, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_UINT32(1, g_mockMdnsBegins);

  // Mid-session loss well after the boot deadline: retry only, never a
  // takeover (the fallback is boot-scoped by design).
  g_mockWifiStatus = WL_DISCONNECTED;
  advance(40000);  // t = 70 s
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Disconnected, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_INT(WIFI_STA, g_mockWifiMode);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockSoftApCalls);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockMdnsEnds);
  TEST_ASSERT_TRUE(logHas(LogLevel::Warn, "link lost"));

  const uint32_t begins = g_mockWifiBeginCalls;
  advance(WIFI_RETRY_INTERVAL_MS);  // first backoff window elapses -> retry
  TEST_ASSERT_EQUAL_UINT32(begins + 1, g_mockWifiBeginCalls);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connecting, (int)g_wifi->state());
}

static void test_boot_deadline_takes_over_setup_ap() {
  g_wifi->begin(credSettings("benchnet"));

  // Never connects; retries keep the STA side busy through the window.
  for (uint32_t t = 0; t < WIFI_FALLBACK_AP_AFTER_MS; t += 1000) {
    advance(1000);
  }

  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_INT(WIFI_AP, g_mockWifiMode);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockSoftApCalls);
  char expected[96];
  snprintf(expected, sizeof(expected),
           "wifi: no connection within %u s, starting setup AP",
           static_cast<unsigned>(WIFI_FALLBACK_AP_AFTER_MS / 1000));
  TEST_ASSERT_TRUE(logHas(LogLevel::Warn, expected));
  // The setup AP also publishes the hostname for mDNS.
  TEST_ASSERT_EQUAL_UINT32(1, g_mockMdnsBegins);

  // AP mode is sticky: liveness passes with a nonzero softAP address.
  advance(30000);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_UINT32(1, g_mockSoftApCalls);
}

static void test_connected_at_deadline_instant_prefers_connected() {
  g_wifi->begin(credSettings("benchnet"));

  // A connect that lands exactly at the deadline tick must resolve through
  // the connected branch, which runs before the fallback check.
  g_mockWifiStatus = WL_CONNECTED;
  advance(WIFI_FALLBACK_AP_AFTER_MS);

  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connected, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_UINT32(0, g_mockSoftApCalls);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockMdnsBegins);

  // And that resolution kills the fallback for the whole session.
  g_mockWifiStatus = WL_DISCONNECTED;
  advance(30000);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Disconnected, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_UINT32(0, g_mockSoftApCalls);
}

static void test_empty_credentials_go_straight_to_ap() {
  g_wifi->begin(emptySettings());

  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_INT(WIFI_AP, g_mockWifiMode);
  TEST_ASSERT_EQUAL_UINT32(1, g_mockSoftApCalls);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockWifiBeginCalls);

  advance(120000);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_UINT32(1, g_mockSoftApCalls);  // liveness passes
  TEST_ASSERT_EQUAL_UINT32(0, g_mockWifiBeginCalls);
}

// The retry schedule doubles from WIFI_RETRY_INTERVAL_MS and clamps at
// WIFI_MAX_RETRY_MS, exactly like scheduleRetry in wifi_service.cpp.
static uint32_t backoffGap(int step) {
  uint32_t gap = WIFI_RETRY_INTERVAL_MS;
  for (int i = 0; i < step && gap < WIFI_MAX_RETRY_MS; ++i) {
    gap *= 2;
  }
  return gap > WIFI_MAX_RETRY_MS ? WIFI_MAX_RETRY_MS : gap;
}

static void test_retry_backoff_doubles_then_clamps() {
  g_wifi->begin(credSettings("benchnet"));

  // Resolve the boot episode first so the 30 s deadline cannot interfere
  // with the (up to 60 s) backoff waits below.
  g_mockWifiStatus = WL_CONNECTED;
  advance(1);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connected, (int)g_wifi->state());

  // Now measure the retry gaps after each failure. Entry into the helper is
  // always "a startSta just happened (connecting_) or a link just died",
  // and the first tick fires the failure branch.
  g_mockWifiStatus = WL_CONNECT_FAILED;
  uint32_t expected[6];
  for (int i = 0; i < 6; ++i) {
    expected[i] = backoffGap(i);
  }
  uint32_t gaps[6] = {0, 0, 0, 0, 0, 0};

  for (int i = 0; i < 6; ++i) {
    const uint32_t start = g_mockMillis;
    const uint32_t begins = g_mockWifiBeginCalls;
    advance(1);  // failure (link lost or connect-failed)
    while (g_mockWifiBeginCalls == begins) {
      advance(1);
      TEST_ASSERT_LESS_THAN_UINT32(70000, g_mockMillis - start);
    }
    gaps[i] = g_mockMillis - start - 1;
  }

  TEST_ASSERT_EQUAL_UINT32_ARRAY(expected, gaps, 6);
}

static void test_takeover_exit_via_reconnect() {
  g_wifi->begin(credSettings("benchnet"));
  for (uint32_t t = 0; t < WIFI_FALLBACK_AP_AFTER_MS; t += 1000) {
    advance(1000);
  }
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  const uint32_t begins = g_mockWifiBeginCalls;

  g_wifi->requestReconnect();
  advance(1);

  TEST_ASSERT_EQUAL_INT(WIFI_STA, g_mockWifiMode);
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Connecting, (int)g_wifi->state());
  // Exactly one fresh startSta, regardless of how many boot retries the
  // pre-takeover minute performed.
  TEST_ASSERT_EQUAL_UINT32(begins + 1, g_mockWifiBeginCalls);
  TEST_ASSERT_TRUE(logHas(LogLevel::Info, "wifi: connecting to"));
}

static void test_reconnect_guard_without_credentials() {
  g_wifi->begin(emptySettings());
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());

  g_wifi->requestReconnect();
  advance(1);

  // No stored credentials: the request is a no-op, the AP stays up.
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_INT(WIFI_AP, g_mockWifiMode);
  TEST_ASSERT_EQUAL_UINT32(0, g_mockWifiBeginCalls);
}

static void test_ap_liveness_restart() {
  g_wifi->begin(emptySettings());
  TEST_ASSERT_EQUAL_UINT32(1, g_mockSoftApCalls);

  // softAP reports a zero address: the service notices after the 10 s
  // liveness window and re-runs the AP bring-up.
  g_mockSoftApIp = IPAddress(0, 0, 0, 0);
  advance(10000);

  TEST_ASSERT_EQUAL_UINT32(2, g_mockSoftApCalls);
  TEST_ASSERT_TRUE(logHas(LogLevel::Warn, "setup AP is not running, retrying"));
  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
}

static void test_ap_start_failure_is_retried() {
  g_mockSoftApOk = false;
  // A softAP that failed to start has no address. The 10 s liveness probe
  // is the mechanism that retries the bring-up (same path as the restart
  // test above).
  g_mockSoftApIp = IPAddress(0, 0, 0, 0);
  g_wifi->begin(emptySettings());

  TEST_ASSERT_EQUAL_INT((int)core::WifiState::Ap, (int)g_wifi->state());
  TEST_ASSERT_EQUAL_UINT32(1, g_mockSoftApCalls);
  TEST_ASSERT_TRUE(logHas(LogLevel::Error, "setup AP failed to start"));

  advance(10000);
  TEST_ASSERT_EQUAL_UINT32(2, g_mockSoftApCalls);  // liveness restart
}

static void test_accessors_reflect_mode() {
  g_wifi->begin(credSettings("benchnet"));
  g_mockWifiStatus = WL_CONNECTED;
  advance(1);

  TEST_ASSERT_EQUAL_STRING("192.168.1.50", g_wifi->ipAddress().c_str());
  TEST_ASSERT_EQUAL_STRING("benchnet", g_wifi->ssid().c_str());
  TEST_ASSERT_EQUAL_INT32(-54, g_wifi->rssi());
  TEST_ASSERT_EQUAL_STRING("fruitsnack", g_wifi->hostname().c_str());

  // A fresh service in setup-AP mode reports the softAP address instead.
  g_wifi->~WifiServiceReal();
  g_wifi = new (g_wifiStorage) WifiServiceReal();
  g_wifi->begin(emptySettings());
  TEST_ASSERT_EQUAL_STRING("192.168.4.1", g_wifi->ipAddress().c_str());
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(test_boot_connect_resolves_and_loss_keeps_retrying);
  RUN_TEST(test_boot_deadline_takes_over_setup_ap);
  RUN_TEST(test_connected_at_deadline_instant_prefers_connected);
  RUN_TEST(test_empty_credentials_go_straight_to_ap);
  RUN_TEST(test_retry_backoff_doubles_then_clamps);
  RUN_TEST(test_takeover_exit_via_reconnect);
  RUN_TEST(test_reconnect_guard_without_credentials);
  RUN_TEST(test_ap_liveness_restart);
  RUN_TEST(test_ap_start_failure_is_retried);
  RUN_TEST(test_accessors_reflect_mode);
  return UNITY_END();
}
