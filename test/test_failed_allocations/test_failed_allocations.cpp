// Unit tests: which failed memory requests count as Wi-Fi running out of memory to send with.
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_failed_allocations.

#include <unity.h>

#include "display/util/FailedAllocations.h"

constexpr uint32_t DMA = 1 << 3;
constexpr uint32_t WIFI_PACKET = 0x80c; // internal + DMA + 8 bit, what the Wi-Fi driver asks for
constexpr uint32_t INTERNAL_ONLY = 0x804;

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

void test_starts_at_zero() {
    FailedAllocations failed;
    TEST_ASSERT_EQUAL_UINT32(0, failed.total);
    TEST_ASSERT_EQUAL_UINT32(0, failed.dma);
}

void test_remembers_the_last_packet_without_memory() {
    FailedAllocations failed;
    failed.add(1622, WIFI_PACKET, DMA, 5000);
    failed.add(1700, WIFI_PACKET, DMA, 9000);
    TEST_ASSERT_EQUAL_UINT32(2, failed.total);
    TEST_ASSERT_EQUAL_UINT32(2, failed.dma);
    TEST_ASSERT_EQUAL_UINT32(1700, failed.dmaSize);
    TEST_ASSERT_EQUAL_UINT32(9000, failed.dmaAtMs);
}

// Other requests can fail without harm, for example when they then get slow memory.
void test_other_requests_do_not_count_as_packets() {
    FailedAllocations failed;
    failed.add(1622, WIFI_PACKET, DMA, 5000);
    failed.add(4000, INTERNAL_ONLY, DMA, 9000);
    TEST_ASSERT_EQUAL_UINT32(2, failed.total);
    TEST_ASSERT_EQUAL_UINT32(1, failed.dma);
    TEST_ASSERT_EQUAL_UINT32(1622, failed.dmaSize);
    TEST_ASSERT_EQUAL_UINT32(5000, failed.dmaAtMs);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_starts_at_zero);
    RUN_TEST(test_remembers_the_last_packet_without_memory);
    RUN_TEST(test_other_requests_do_not_count_as_packets);
    return UNITY_END();
}
