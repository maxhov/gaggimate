// Unit tests: when is the heater on without the boiler getting warmer? A thermometer that came off keeps giving valid
// values, so the controller goes on heating. Host-side, no ESP32/Arduino runtime — pio test -e native -f test_heating_check.

#include <unity.h>

#include "display/util/HeatingCheck.h"

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

struct Display {
    HeatingCheck check;
    uint32_t now = 0xFFFFFF00; // the clock starts again from 0 during every test
    bool failed = false;

    // The controller reports every 250 ms. Returns after how many seconds the check gave the alarm, or -1.
    float run(float seconds, float from, float to, float heaterPower, bool waterMoves = false) {
        for (float t = 0; t < seconds; t += 0.25f) {
            now += 250;
            if (check.update(now, from + (to - from) * t / seconds, heaterPower, waterMoves)) {
                failed = true;
                return t;
            }
        }
        return -1;
    }
};

void test_loose_thermometer_gives_an_alarm() {
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 30.0f, Display().run(60, 22, 22, 100));
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 30.0f, Display().run(60, 60, 60, 100));
}

void test_thermometer_that_comes_off_a_hot_boiler_gives_an_alarm() {
    Display display;
    display.run(600, 93, 93, 7);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 30.0f, display.run(60, 93, 40, 100));
}

void test_slowly_warming_air_does_not_hide_a_loose_thermometer() {
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 30.0f, Display().run(60, 22, 32, 100));
}

void test_real_warm_up_gives_no_alarm() {
    // Recorded on a Gaggia Classic E24 (230 V): seconds, temperature, heater power.
    static const float RECORDING[][3] = {
        {1, 26.9, 100},  {5, 27.2, 100},  {8, 28.7, 100},  {11, 32.1, 100}, {14, 34.9, 100}, {17, 42.3, 100}, {20, 49.3, 100},
        {23, 52.8, 100}, {26, 60.1, 100}, {29, 65.1, 100}, {32, 68.2, 100}, {35, 72.6, 95},  {38, 77.4, 76},  {41, 79.7, 67},
        {44, 83.4, 51},  {47, 86.6, 44},  {50, 87.5, 45},  {53, 88.7, 44},  {56, 88.7, 51},  {59, 88.6, 56},  {62, 88.2, 60},
        {66, 88.0, 61},  {69, 88.2, 58},  {72, 88.9, 54},  {75, 89.7, 48},  {78, 90.7, 43},  {81, 91.7, 38},  {84, 92.5, 34},
        {87, 93.1, 32},  {90, 93.4, 30},  {93, 93.5, 34},  {96, 93.5, 34},  {99, 93.3, 35},  {159, 95.0, 18}, {219, 94.2, 11},
        {279, 93.8, 8},  {339, 93.3, 10}, {399, 93.2, 6},  {459, 93.2, 6}};
    Display display;
    for (size_t i = 1; i < sizeof(RECORDING) / sizeof(RECORDING[0]); i++) {
        const auto *from = RECORDING[i - 1], *to = RECORDING[i];
        display.run(to[0] - from[0], from[1], to[1], from[2]);
        TEST_ASSERT_FALSE(display.failed);
    }
}

void test_keeping_the_temperature_gives_no_alarm() {
    Display display;
    display.run(3600, 93, 93, 7);
    display.run(3600, 145, 145, 30);
    display.run(3600, 93, 93, 70); // a much larger machine
    TEST_ASSERT_FALSE(display.failed);
}

void test_cold_water_gives_no_alarm() {
    Display display;
    display.run(140, 93, 45, 100, true); // a large pot of hot water
    display.run(10, 45, 40, 100);        // the cold water still spreads
    display.run(20, 40, 75, 100);
    TEST_ASSERT_FALSE(display.failed);
}

void test_steaming_gives_no_alarm() {
    Display display;
    display.run(120, 145, 112, 100);
    display.run(20, 112, 145, 100);
    TEST_ASSERT_FALSE(display.failed);
}

void test_running_water_does_not_hide_a_loose_thermometer() {
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 180.0f, Display().run(300, 22, 22, 100, true));
}

void test_time_without_measurements_does_not_count() {
    Display display;
    display.run(10, 22, 22, 100);
    display.now += 60000;
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 20.0f, display.run(60, 22, 22, 100));
}

void test_heater_that_was_off_starts_a_new_check() {
    Display display;
    display.run(29, 22, 22, 100);
    display.check.reset();
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 30.0f, display.run(60, 22, 22, 100));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_loose_thermometer_gives_an_alarm);
    RUN_TEST(test_thermometer_that_comes_off_a_hot_boiler_gives_an_alarm);
    RUN_TEST(test_slowly_warming_air_does_not_hide_a_loose_thermometer);
    RUN_TEST(test_real_warm_up_gives_no_alarm);
    RUN_TEST(test_keeping_the_temperature_gives_no_alarm);
    RUN_TEST(test_cold_water_gives_no_alarm);
    RUN_TEST(test_steaming_gives_no_alarm);
    RUN_TEST(test_running_water_does_not_hide_a_loose_thermometer);
    RUN_TEST(test_time_without_measurements_does_not_count);
    RUN_TEST(test_heater_that_was_off_starts_a_new_check);
    return UNITY_END();
}
