#include "NetworkMemory.h"
#include <esp_heap_caps.h>
#include <esp_wifi.h>

// lwIP and the Wi-Fi setup of Arduino are fixed when they are built. The linker sends their calls through here instead
// (--wrap in platformio.ini).
extern "C" {
void *__real_mem_malloc(size_t size);
esp_err_t __real_esp_wifi_init(const wifi_init_config_t *config);

// mem_free() works for both kinds of memory. The Wi-Fi driver copies a packet before sending it, so it can wait anywhere.
void *__wrap_mem_malloc(size_t size) {
    if (!network_memory::isPacket(size))
        return __real_mem_malloc(size);
    return heap_caps_malloc_prefer(size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

esp_err_t __wrap_esp_wifi_init(const wifi_init_config_t *config) {
    if (config == nullptr)
        return __real_esp_wifi_init(config);
    wifi_init_config_t limited = *config;
    network_memory::limitSendBuffers(limited);
    return __real_esp_wifi_init(&limited);
}
}
