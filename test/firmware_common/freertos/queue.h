// A queue for one item: all that the controller uses.
#pragma once

#include <cstring>
#include <freertos/FreeRTOS.h>
#include <vector>

#define configASSERT(x) ((void)(x))

struct FakeQueue {
    std::vector<uint8_t> item;
    bool full = false;
};
typedef FakeQueue *QueueHandle_t;

inline QueueHandle_t xQueueCreate(UBaseType_t, UBaseType_t itemSize) { return new FakeQueue{std::vector<uint8_t>(itemSize)}; }
inline BaseType_t xQueueOverwrite(QueueHandle_t queue, const void *item) {
    memcpy(queue->item.data(), item, queue->item.size());
    queue->full = true;
    return pdTRUE;
}
inline BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t) {
    if (!queue->full)
        return pdFALSE;
    memcpy(item, queue->item.data(), queue->item.size());
    queue->full = false;
    return pdTRUE;
}
