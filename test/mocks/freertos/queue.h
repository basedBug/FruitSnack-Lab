// Host shadow for <freertos/queue.h>. The router only sends; the shadow
// captures the posted commands in a vector and can be told to refuse (the
// queue-full path). Nothing else about the FreeRTOS queue is mirrored.
#pragma once

#include <vector>

#include "core/command.h"
#include "freertos/FreeRTOS.h"

typedef void *QueueHandle_t;

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS pdTRUE

inline std::vector<core::Command> g_mockCommands;
inline bool g_mockQueueFull = false;

inline BaseType_t xQueueSend(QueueHandle_t, const void *item, TickType_t) {
  if (g_mockQueueFull) return pdFALSE;
  g_mockCommands.push_back(*static_cast<const core::Command *>(item));
  return pdTRUE;
}
