// Host shadow for <esp_task_wdt.h>. The app tasks subscribe and feed; the
// shadow counts both so the suite can pin the watchdog wiring without
// mirroring the framework's panic path.
#pragma once

#include <stdint.h>

#ifndef ESP_OK
#define ESP_OK 0
#endif

inline uint32_t g_mockWdtAdds = 0;
inline uint32_t g_mockWdtFeeds = 0;

inline int esp_task_wdt_add(void *) {
  ++g_mockWdtAdds;
  return ESP_OK;
}

inline int esp_task_wdt_reset() {
  ++g_mockWdtFeeds;
  return ESP_OK;
}

inline int esp_task_wdt_delete(void *) { return ESP_OK; }
