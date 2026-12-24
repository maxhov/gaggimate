// Locks do nothing: the tasks of FakeBoard.h only take turns in delay().
#pragma once

#include <freertos/FreeRTOS.h>

typedef void *SemaphoreHandle_t;

inline SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return reinterpret_cast<SemaphoreHandle_t>(1); }
inline void vSemaphoreDelete(SemaphoreHandle_t) {}
inline BaseType_t xSemaphoreTakeRecursive(SemaphoreHandle_t, TickType_t) { return pdTRUE; }
inline BaseType_t xSemaphoreGiveRecursive(SemaphoreHandle_t) { return pdTRUE; }
