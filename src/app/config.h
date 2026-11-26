// Build-time hardware and service configuration.
#pragma once

#include <Arduino.h>

#define FW_NAME "FruitSnack"
#define FW_VERSION "2.0.0"

// NTC100K divider: 3V3 -- 4.7k -- GPIO2 -- NTC -- GND.
#ifndef PIN_NTC
#define PIN_NTC GPIO_NUM_2
#endif

// Heater MOSFET gate.
#ifndef PIN_HEATER_PWM
#define PIN_HEATER_PWM GPIO_NUM_21
#endif
#define HEATER_PWM_FREQ_HZ 1000
#define HEATER_PWM_BITS 8

// Onboard WS2812 on the ESP32-S3-DevKitC-1.
#ifndef PIN_STATUS_LED
#define PIN_STATUS_LED GPIO_NUM_48
#endif
#define STATUS_LED_COUNT 1
#define STATUS_LED_BRIGHTNESS 32

// UART console and MATLAB/Simulink telemetry tap.
#define UART_BAUD 921600
#define UART_TX_PIN 43
#define UART_RX_PIN 44

// Optional local first-boot defaults. Copy secrets.example.h to secrets.h
// (git-ignored) to provide credentials without committing them.
#if __has_include("secrets.h")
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
#define HTTP_PORT 80

// Storage and logs.
#define SETTINGS_NAMESPACE "fruitsnack"
#define SETTINGS_KEY "settings"
#define LOG_HISTORY_SIZE 200
#define LOG_LINE_LENGTH 160

// Endpoint limits.
#define MAX_LOG_RESPONSE_LINES 60
