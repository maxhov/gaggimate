// Queues for the tasks of FakeBoard.h.
#pragma once

#include <Arduino.h>
#include <cstring>
#include <deque>
#include <freertos/FreeRTOS.h>
#include <vector>

#define configASSERT(x) ((void)(x))

struct FakeQueue {
    size_t depth;
    size_t itemSize;
    std::deque<std::vector<uint8_t>> items;
};
typedef FakeQueue *QueueHandle_t;

inline QueueHandle_t xQueueCreate(UBaseType_t depth, UBaseType_t itemSize) { return new FakeQueue{depth, itemSize, {}}; }
inline void vQueueDelete(QueueHandle_t queue) { delete queue; }
inline void xQueueReset(QueueHandle_t queue) { queue->items.clear(); }
inline UBaseType_t uxQueueSpacesAvailable(QueueHandle_t queue) { return queue->depth - queue->items.size(); }
inline BaseType_t xQueueSend(QueueHandle_t queue, const void *item, TickType_t) {
    if (queue->items.size() >= queue->depth)
        return pdFALSE;
    const auto *bytes = static_cast<const uint8_t *>(item);
    queue->items.emplace_back(bytes, bytes + queue->itemSize);
    return pdTRUE;
}
inline BaseType_t xQueueOverwrite(QueueHandle_t queue, const void *item) {
    queue->items.clear();
    return xQueueSend(queue, item, 0);
}
inline BaseType_t xQueueReceive(QueueHandle_t queue, void *item, TickType_t ticks) {
    for (TickType_t waited = 0; queue->items.empty(); waited++) {
        if (waited >= ticks)
            return pdFALSE;
        delay(1);
    }
    memcpy(item, queue->items.front().data(), queue->itemSize);
    queue->items.pop_front();
    return pdTRUE;
}
