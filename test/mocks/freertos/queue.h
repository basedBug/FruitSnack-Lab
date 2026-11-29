// Host shadow for <freertos/queue.h>. The router suite only sends; the
// shadow captures the posted commands in a vector and can be told to refuse
// (the queue-full path). The app suite also creates, receives, peeks and
// overwrites: creation hands out distinct non-null tokens, receive drains
// the captured command vector, and the single-slot state queue is one
// overwrite buffer (xQueueOverwrite semantics). Nothing else about the
// FreeRTOS queue is mirrored.
#pragma once

#include <cstring>
#include <vector>

#include "core/command.h"
#include "core/types.h"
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

inline uint64_t g_mockQueueCounter = 0;

inline QueueHandle_t xQueueCreate(UBaseType_t, UBaseType_t) {
  return reinterpret_cast<QueueHandle_t>(++g_mockQueueCounter);
}

inline BaseType_t xQueueReceive(QueueHandle_t, void *out, TickType_t) {
  if (g_mockCommands.empty()) return pdFALSE;
  *static_cast<core::Command *>(out) = g_mockCommands.front();
  g_mockCommands.erase(g_mockCommands.begin());
  return pdTRUE;
}

// The state queue is one overwrite slot; the io task peeks it.
inline bool g_mockStateReady = false;

struct MockStateSlot {
  alignas(core::State) unsigned char bytes[sizeof(core::State)] = {};
};

inline MockStateSlot g_mockStateSlot{};

inline BaseType_t xQueueOverwrite(QueueHandle_t, const void *item) {
  std::memcpy(g_mockStateSlot.bytes, item, sizeof(core::State));
  g_mockStateReady = true;
  return pdTRUE;
}

inline BaseType_t xQueuePeek(QueueHandle_t, void *out, TickType_t) {
  if (!g_mockStateReady) return pdFALSE;
  std::memcpy(out, g_mockStateSlot.bytes, sizeof(core::State));
  return pdTRUE;
}
