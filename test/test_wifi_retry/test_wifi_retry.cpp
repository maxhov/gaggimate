// Unit tests: when the display tries your own Wi-Fi again after it fell back to its own access point.
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_wifi_retry.

#include <unity.h>

#include "display/util/WifiRetry.h"

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

void test_waits_a_minute_between_tries() {
    TEST_ASSERT_FALSE(wifiRetryDue(59999, 0, false));
    TEST_ASSERT_TRUE(wifiRetryDue(60000, 0, false));
}

// Trying means scanning other channels, which would throw off whoever is setting up the machine.
void test_leaves_someone_on_the_access_point_alone() { TEST_ASSERT_FALSE(wifiRetryDue(3600000, 1, false)); }

// The scan also takes radio time from the link to the controller.
void test_does_not_disturb_a_busy_machine() { TEST_ASSERT_FALSE(wifiRetryDue(3600000, 0, true)); }

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_waits_a_minute_between_tries);
    RUN_TEST(test_leaves_someone_on_the_access_point_alone);
    RUN_TEST(test_does_not_disturb_a_busy_machine);
    return UNITY_END();
}
