// Fake time, pins and tasks. Include once per test program. Tasks take turns like on the machine: one runs until it waits
// in delay(). Time only moves when all of them wait, so a test of several minutes takes a moment and always gives the
// same result.
#pragma once

#include <Arduino.h>
#include <ucontext.h>

#include "arduino/Print.cpp"
#include "arduino/Stream.cpp"
#include "arduino/WString.cpp"

extern "C" {
#include "arduino/stdlib_noniso.c"
#define reverse noniso_reverse // both files have their own
#include "noniso_extra.c"
#undef reverse
}

namespace board {
struct Task {
    std::function<void()> run;
    uint64_t wakeUs = 0;
    bool notified = false;
    bool waitsForNotification = false;
    ucontext_t context{};
    std::vector<char> stack = std::vector<char>(256 * 1024);
};

inline uint64_t nowUs = 0;
inline std::array<int, 64> outputs{};
inline std::array<int, 64> inputs{};
inline uint32_t boardIdMilliVolts = 0;
inline std::vector<std::unique_ptr<Task>> tasks;
inline Task *current = nullptr; // nullptr = the test itself
inline ucontext_t testContext;

inline void reset() {
    nowUs = 1000000;
    outputs.fill(LOW);
    inputs.fill(HIGH); // buttons and switches are active low
    tasks.clear();
}

inline Task *startTask(std::function<void()> run) {
    auto task = std::make_unique<Task>();
    task->run = std::move(run);
    task->wakeUs = nowUs;
    getcontext(&task->context);
    task->context.uc_stack.ss_sp = task->stack.data();
    task->context.uc_stack.ss_size = task->stack.size();
    task->context.uc_link = nullptr; // tasks never return
    makecontext(&task->context, []() { current->run(); }, 0);
    tasks.push_back(std::move(task));
    return tasks.back().get();
}

inline void every(uint32_t intervalMs, std::function<void()> run) {
    startTask([intervalMs, run]() {
        while (true) {
            run();
            delay(intervalMs);
        }
    });
}

inline void wait(uint64_t us) {
    if (current != nullptr) {
        Task *task = current;
        task->wakeUs = nowUs + us;
        swapcontext(&task->context, &testContext);
        return;
    }
    const uint64_t end = nowUs + us;
    while (true) {
        Task *next = nullptr;
        for (auto &task : tasks)
            if (task->wakeUs <= end && (next == nullptr || task->wakeUs < next->wakeUs))
                next = task.get();
        if (next == nullptr)
            break;
        nowUs = std::max(nowUs, next->wakeUs);
        current = next;
        swapcontext(&testContext, &next->context);
        current = nullptr;
    }
    nowUs = end;
}
} // namespace board

HardwareSerial Serial;
EspClass ESP;

extern "C" {
unsigned long millis(void) { return board::nowUs / 1000; }
unsigned long micros(void) { return board::nowUs; }
int64_t esp_timer_get_time(void) { return static_cast<int64_t>(board::nowUs); }
void delay(uint32_t ms) { board::wait(ms * 1000ULL); }
void delayMicroseconds(uint32_t us) { board::wait(us); }
void yield(void) {}
}

void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t pin, uint8_t value) { board::outputs.at(pin) = value; }
int digitalRead(uint8_t pin) { return board::inputs.at(pin); }
uint32_t analogReadMilliVolts(uint8_t) { return board::boardIdMilliVolts; }
BaseType_t xTaskCreate(TaskFunction_t fn, const char *, uint32_t, void *param, UBaseType_t, TaskHandle_t *handle) {
    board::Task *task = board::startTask([fn, param]() { fn(param); });
    if (handle)
        *handle = task;
    return pdPASS;
}
void vTaskDelete(TaskHandle_t handle) {
    auto &tasks = board::tasks;
    tasks.erase(std::remove_if(tasks.begin(), tasks.end(), [handle](auto &task) { return task.get() == handle; }), tasks.end());
}
BaseType_t xTaskNotifyGive(TaskHandle_t handle) {
    auto *task = static_cast<board::Task *>(handle);
    task->notified = true;
    if (task->waitsForNotification)
        task->wakeUs = board::nowUs;
    return pdPASS;
}
uint32_t ulTaskNotifyTake(BaseType_t, TickType_t ticks) {
    board::Task *task = board::current;
    if (!task->notified) {
        task->waitsForNotification = true;
        delay(ticks);
        task->waitsForNotification = false;
    }
    const bool notified = task->notified;
    task->notified = false;
    return notified;
}
