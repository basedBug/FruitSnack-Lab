// Host shadow for <freertos/FreeRTOS.h>. command_router.h needs the
// FreeRTOS integer types; the host scheduler itself is not mirrored.
#pragma once

#include <stdint.h>

typedef int BaseType_t;
typedef unsigned int UBaseType_t;
typedef uint32_t TickType_t;

#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
