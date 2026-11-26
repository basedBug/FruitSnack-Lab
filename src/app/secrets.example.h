// Optional local first-boot credentials.
//
// Copy this file to src/app/secrets.h and uncomment the values you need.
// src/app/secrets.h is git-ignored and must never be committed.
//
// These values are only applied when the corresponding NVS setting is empty.
// Settings saved from the dashboard or console always take precedence.
// To fall back to these values, run `wifi clear` and reboot.
//
// Run a clean build after creating or editing secrets.h:
//     pio run -t clean
//
// The values are compiled into the firmware image. Do not distribute builds
// made with real credentials.
//
// #define WIFI_SSID "your-ssid"
// #define WIFI_PASSWORD "your-password"
// #define MDNS_HOSTNAME "fruitsnack"
