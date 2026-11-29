// Host shadow for <freertos/task.h>. The app suite runs the real task
// bodies on the host: xTaskCreatePinnedToCore / xTaskCreate capture the
// entry points, and the delay functions advance the mock clock. After a
// configurable number of delays (g_mockTaskDelayLimit, 0 = never) the
// delay throws MockTaskYield, which unwinds the task's for(;;) loop back
// to the test's try/catch — a single-threaded stand-in for the scheduler
// preempting the task. Nothing else about FreeRTOS tasks is mirrored.
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#include "Arduino.h"
#include "freertos/FreeRTOS.h"

#ifndef pdPASS
#define pdPASS 1
#endif

struct MockTaskYield {};

struct MockTaskDef {
  void (*fn)(void *) = nullptr;
  void *arg = nullptr;
  std::string name;
  uint8_t prio = 0;
  int8_t core = -1;
};

inline std::vector<MockTaskDef> g_mockTaskDefs;
inline uint32_t g_mockTaskDelayLimit = 0;
inline uint32_t g_mockTaskDelays = 0;

inline void mockTaskTick() {
  if (g_mockTaskDelayLimit != 0 && ++g_mockTaskDelays >= g_mockTaskDelayLimit) {
    throw MockTaskYield{};
  }
}

inline BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *),
                                          const char *name, uint32_t,
                                          void *arg, UBaseType_t prio,
                                          void *, UBaseType_t core) {
  g_mockTaskDefs.push_back(
      {fn, arg, name ? name : "", static_cast<uint8_t>(prio),
       static_cast<int8_t>(core)});
  return pdPASS;
}

inline BaseType_t xTaskCreate(void (*fn)(void *), const char *name, uint32_t,
                             void *arg, UBaseType_t prio, void *) {
  g_mockTaskDefs.push_back(
      {fn, arg, name ? name : "", static_cast<uint8_t>(prio), -1});
  return pdPASS;
}

inline void vTaskDelay(TickType_t ms) {
  g_mockMillis += ms;
  mockTaskTick();
}

inline void vTaskDelayUntil(TickType_t *wake, TickType_t increment) {
  *wake += increment;
  g_mockMillis = *wake;
  mockTaskTick();
}

inline void vTaskDelete(void *) {}

inline TickType_t xTaskGetTickCount() { return g_mockMillis; }
