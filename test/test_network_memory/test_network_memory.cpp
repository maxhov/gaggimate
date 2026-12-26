// Unit tests: which network memory leaves internal RAM, and how much the Wi-Fi driver may take of what is left.
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_network_memory.

#include <unity.h>

#include "display/util/NetworkMemory.h"

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

struct WifiConfig {
    int dynamic_tx_buf_num;
    int static_tx_buf_num;
};

void test_full_packets_go_to_external_memory() {
    TEST_ASSERT_TRUE(network_memory::isPacket(1436 + 54)); // a full TCP segment with its headers
    TEST_ASSERT_TRUE(network_memory::isPacket(700));       // the last piece of a file
}

void test_small_bookkeeping_stays_in_fast_memory() {
    TEST_ASSERT_FALSE(network_memory::isPacket(20));  // a segment descriptor
    TEST_ASSERT_FALSE(network_memory::isPacket(200)); // a connection
}

void test_wifi_cannot_take_all_memory() {
    WifiConfig config{32, 0}; // what Arduino asks for
    network_memory::limitSendBuffers(config);
    // Measured on the display: 35 KB is free, and the web server itself takes up to 9 KB. Keep 10 KB for everything else.
    TEST_ASSERT_LESS_OR_EQUAL((35 - 9 - 10) * 1024, config.dynamic_tx_buf_num * 1626);
    TEST_ASSERT_GREATER_OR_EQUAL(7, config.dynamic_tx_buf_num); // the connections of one browser, live data included
    TEST_ASSERT_EQUAL(0, config.static_tx_buf_num);
}

void test_a_lower_limit_is_kept() {
    WifiConfig config{4, 0};
    network_memory::limitSendBuffers(config);
    TEST_ASSERT_EQUAL(4, config.dynamic_tx_buf_num);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_full_packets_go_to_external_memory);
    RUN_TEST(test_small_bookkeeping_stays_in_fast_memory);
    RUN_TEST(test_wifi_cannot_take_all_memory);
    RUN_TEST(test_a_lower_limit_is_kept);
    return UNITY_END();
}
