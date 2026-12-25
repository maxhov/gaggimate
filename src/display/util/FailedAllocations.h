#ifndef FAILEDALLOCATIONS_H
#define FAILEDALLOCATIONS_H

#include <cstdint>

// Counts memory requests that failed. The Wi-Fi driver needs a block of DMA memory for every packet and drops the packet
// without an error when there is none, so this is the only trace of it.
struct FailedAllocations {
    uint32_t total = 0;
    uint32_t dma = 0;
    uint32_t dmaSize = 0; // of the last one
    uint32_t dmaAtMs = 0;

    // Runs inside the allocator, on both cores and possibly while flash cannot be read: always inline, no locks, no logging.
    __attribute__((always_inline)) inline void add(uint32_t size, uint32_t caps, uint32_t dmaCap, uint32_t nowMs) {
        __atomic_fetch_add(&total, 1, __ATOMIC_RELAXED);
        if ((caps & dmaCap) == 0)
            return;
        dmaSize = size;
        dmaAtMs = nowMs;
        __atomic_fetch_add(&dma, 1, __ATOMIC_RELAXED);
    }
};

#endif // FAILEDALLOCATIONS_H
