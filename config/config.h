// Build-time hardware and service configuration.
//
// Keep this header free of Arduino/ESP-IDF types so the native tests can
// include it. Pin macros are numeric and still overridable with -D.
#pragma once

#define FW_NAME "FruitSnack"
#define FW_VERSION "2.0.0"

// NTC100K divider: 3V3 -- 4.7k -- GPIO1 -- NTC -- GND.
#ifndef PIN_NTC
#define PIN_NTC 1
#endif

// Heater MOSFET gate.
#ifndef PIN_HEATER_PWM
#define PIN_HEATER_PWM 21
#endif
#define HEATER_PWM_FREQ_HZ 1000
#define HEATER_PWM_BITS 8

// Onboard WS2812 on the ESP32-S3-DevKitC-1.
#ifndef PIN_STATUS_LED
#define PIN_STATUS_LED 48
#endif

// UART console and MATLAB/Simulink telemetry tap.
#define UART_BAUD 921600
#define UART_TX_PIN 43
#define UART_RX_PIN 44

// Optional local first-boot defaults. Copy secrets.example.h to secrets.h
// (git-ignored) to provide credentials without committing them.
#if __has_include("secrets.h") && !defined(PIO_UNIT_TESTING)
#include "secrets.h"
#endif

// Network.
#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif
#ifndef MDNS_HOSTNAME
#define MDNS_HOSTNAME "fruitsnack"
#endif
#define WIFI_FALLBACK_AP_SSID "FruitSnack-Setup"
#define WIFI_CONNECT_TIMEOUT_MS 20000
#define WIFI_RETRY_INTERVAL_MS 5000
#define WIFI_MAX_RETRY_MS 60000
// Retry cadence while serving the setup AP: the liveness restart and a failed
// softAP start share it.
#define WIFI_AP_RETRY_INTERVAL_MS 10000

// Boot-only fallback: if the stored network is unreachable this long after
// boot, the controller takes over with the setup AP so it stays usable.
#ifndef WIFI_FALLBACK_AP_AFTER_MS
#define WIFI_FALLBACK_AP_AFTER_MS 30000
#endif
#define HTTP_PORT 80

// Storage and logs.
#define SETTINGS_NAMESPACE "fruitsnack"
#define SETTINGS_KEY "settings"
#define LOG_HISTORY_SIZE 200
#define LOG_LINE_LENGTH 160

// Endpoint limits.
#define MAX_LOG_RESPONSE_LINES 60
