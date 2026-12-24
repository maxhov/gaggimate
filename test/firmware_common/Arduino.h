// The simulator's Arduino.h, but with pins, tasks and time that a test controls (see FakeBoard.h).
#pragma once

#define pinMode sim_pinMode
#define digitalWrite sim_digitalWrite
#define digitalRead sim_digitalRead
#define xTaskCreate sim_xTaskCreate
#define xTaskCreatePinnedToCore sim_xTaskCreatePinnedToCore
#define vTaskDelete sim_vTaskDelete
#include_next <Arduino.h>
#undef pinMode
#undef digitalWrite
#undef digitalRead
#undef xTaskCreate
#undef xTaskCreatePinnedToCore
#undef vTaskDelete

#ifdef __cplusplus
#include <array>

void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
int digitalRead(uint8_t pin);
uint32_t analogReadMilliVolts(uint8_t pin);
BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *param, UBaseType_t prio, TaskHandle_t *handle);
inline BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack, void *param, UBaseType_t prio,
                                          TaskHandle_t *handle, BaseType_t) {
    return xTaskCreate(fn, name, stack, param, prio, handle);
}
void vTaskDelete(TaskHandle_t task);
BaseType_t xTaskNotifyGive(TaskHandle_t task);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks);
inline double ledcSetup(uint8_t, double, uint8_t) { return 0; }
inline void ledcWrite(uint8_t, uint32_t) {}
inline void ledcAttachPin(uint8_t, uint8_t) {}
#endif

#undef ESP_LOGE
#undef ESP_LOGW
#undef ESP_LOGI
#undef ESP_LOGD
#undef ESP_LOGV
#define ESP_LOGE(...) ((void)0)
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGD(...) ((void)0)
#define ESP_LOGV(...) ((void)0)
