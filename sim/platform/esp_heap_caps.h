// Host shim for esp_heap_caps.h: heap-cap allocs map onto the libc heap.
#pragma once

#include <stdint.h>
#include <stdlib.h>

#define MALLOC_CAP_8BIT 0
#define MALLOC_CAP_32BIT 0
#define MALLOC_CAP_DMA 0
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_DEFAULT 0

static inline void *heap_caps_malloc(size_t size, uint32_t caps) {
    (void)caps;
    return malloc(size);
}
static inline void *heap_caps_calloc(size_t n, size_t size, uint32_t caps) {
    (void)caps;
    return calloc(n, size);
}
static inline void *heap_caps_realloc(void *ptr, size_t size, uint32_t caps) {
    (void)caps;
    return realloc(ptr, size);
}
static inline void heap_caps_free(void *ptr) { free(ptr); }
// No PSRAM/threshold split on the host; the libc heap is the only heap.
static inline void heap_caps_malloc_extmem_enable(size_t limit) { (void)limit; }
// Report a generous, fixed budget so memory-watching UI code stays happy.
static inline size_t heap_caps_get_free_size(uint32_t caps) {
    (void)caps;
    return 4u * 1024u * 1024u;
}
static inline size_t heap_caps_get_total_size(uint32_t caps) {
    (void)caps;
    return 8u * 1024u * 1024u;
}
static inline size_t heap_caps_get_largest_free_block(uint32_t caps) {
    (void)caps;
    return 2u * 1024u * 1024u;
}
static inline size_t heap_caps_get_minimum_free_size(uint32_t caps) { return heap_caps_get_free_size(caps); }
typedef void (*esp_alloc_failed_hook_t)(size_t size, uint32_t caps, const char *function_name);
static inline int heap_caps_register_failed_alloc_callback(esp_alloc_failed_hook_t callback) {
    (void)callback; // the libc heap does not run out
    return 0;
}
