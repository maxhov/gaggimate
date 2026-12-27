// Unit tests: how long must a flush be to bring the boiler back from steam to brew temperature, and what does the
// machine learn from the last one? Host-side, no ESP32/Arduino runtime — pio test -e native -f test_cooling_flush.

#include <cmath>
#include <unity.h>

#include "display/util/CoolingFlush.h"

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

static constexpr float BREW = 93.0f;
static constexpr float OFFSET = 8.0f; // the thermometer sits on the boiler: 101 °C there is 93 °C on the screen

// A boiler that cools as fast as it does, whatever the machine thinks, and a thermometer that shows it late.
struct Machine {
    CoolingFlush flush;
    float realCoolingTime;
    float learned = CoolingFlush::DEFAULT_COOLING_TIME;
    float boiler = 0, shown = 0;
    uint32_t now = 0xFFFFF000; // the clock starts again from 0 during the test

    explicit Machine(float realCoolingTime) : realCoolingTime(realCoolingTime) {}

    bool wait(float seconds, bool water = false) {
        bool news = false;
        for (float t = 0; t < seconds; t += 0.1f) {
            now += 100;
            if (water)
                boiler -= (boiler + OFFSET - CoolingFlush::COLD_WATER) * 0.1f / realCoolingTime;
            shown += (boiler - shown) * 0.1f / 6.0f;
            if (flush.update(now, shown)) {
                learned = flush.learn(learned);
                news = true;
            }
        }
        return news;
    }

    // From this temperature to brew temperature; returns where it landed.
    float coolFrom(float temperature) {
        boiler = shown = temperature;
        const float seconds = CoolingFlush::secondsNeeded(shown, BREW, OFFSET, learned);
        flush.start(shown, OFFSET, seconds);
        wait(seconds, true);
        flush.waterStopped(now, 0.5f);
        TEST_ASSERT_TRUE(wait(CoolingFlush::SETTLE_SECONDS + 1));
        return shown;
    }
};

void test_a_boiler_at_brew_temperature_needs_no_cooling() {
    TEST_ASSERT_EQUAL_FLOAT(0, CoolingFlush::secondsNeeded(93, BREW, OFFSET, 25));
    TEST_ASSERT_EQUAL_FLOAT(0, CoolingFlush::secondsNeeded(20, BREW, OFFSET, 25));
    // A normal flush makes the temperature rise by 4 °C first: that is not a hot boiler.
    TEST_ASSERT_EQUAL_FLOAT(0, CoolingFlush::secondsNeeded(98, BREW, OFFSET, 25));
}

void test_a_hotter_boiler_needs_a_longer_flush() {
    const float warm = CoolingFlush::secondsNeeded(105, BREW, OFFSET, 25);
    const float hot = CoolingFlush::secondsNeeded(130, BREW, OFFSET, 25);
    TEST_ASSERT_TRUE(warm >= CoolingFlush::MIN_SECONDS);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 9.6f, hot);
    TEST_ASSERT_TRUE(hot > warm);
}

void test_a_flush_never_empties_the_tank() {
    TEST_ASSERT_EQUAL_FLOAT(CoolingFlush::MAX_SECONDS, CoolingFlush::secondsNeeded(155, 80, OFFSET, 80));
}

void test_no_brew_temperature_or_reading_gives_a_normal_flush() {
    TEST_ASSERT_EQUAL_FLOAT(0, CoolingFlush::secondsNeeded(130, 0, OFFSET, 25)); // descaler: the boiler stays off
    TEST_ASSERT_EQUAL_FLOAT(0, CoolingFlush::secondsNeeded(NAN, BREW, OFFSET, 25));
    TEST_ASSERT_EQUAL_FLOAT(0, CoolingFlush::secondsNeeded(130, 5, OFFSET, 25)); // colder than the tank
}

void test_a_wrong_stored_value_is_not_used() {
    const float normal = CoolingFlush::secondsNeeded(130, BREW, OFFSET, CoolingFlush::DEFAULT_COOLING_TIME);
    TEST_ASSERT_EQUAL_FLOAT(normal, CoolingFlush::secondsNeeded(130, BREW, OFFSET, 0));
    TEST_ASSERT_EQUAL_FLOAT(normal, CoolingFlush::secondsNeeded(130, BREW, OFFSET, NAN));
    TEST_ASSERT_EQUAL_FLOAT(normal, CoolingFlush::secondsNeeded(130, BREW, OFFSET, 1e9f));
}

void test_a_few_flushes_teach_how_fast_this_boiler_cools() {
    for (const float real : {14.0f, 35.0f, 55.0f}) {
        Machine machine(real);
        for (int i = 0; i < 6; i++)
            machine.coolFrom(130);
        TEST_ASSERT_FLOAT_WITHIN(2.0f, BREW, machine.coolFrom(130));
        TEST_ASSERT_FLOAT_WITHIN(2.0f, BREW, machine.coolFrom(118)); // and from another temperature too
    }
}

void test_the_first_flush_of_a_heavy_boiler_is_too_short_rather_than_too_long() {
    Machine machine(35);
    TEST_ASSERT_TRUE(machine.coolFrom(130) > BREW);
    TEST_ASSERT_TRUE(machine.learned > CoolingFlush::DEFAULT_COOLING_TIME);
}

void test_an_empty_tank_teaches_nothing() {
    Machine machine(1e9f);
    machine.coolFrom(130);
    TEST_ASSERT_EQUAL_FLOAT(CoolingFlush::DEFAULT_COOLING_TIME, machine.learned);
}

// The water that did run still has to reach the thermometer, whatever happens to the flush.
static void assertWaitsButTeachesNothing(CoolingFlush &flush, uint32_t stopped) {
    const uint32_t settled = stopped + static_cast<uint32_t>(CoolingFlush::SETTLE_SECONDS * 1000);
    TEST_ASSERT_FALSE(flush.update(settled - 1000, 110));
    TEST_ASSERT_TRUE(flush.isRunning());
    TEST_ASSERT_FALSE(flush.update(settled, 100));
    TEST_ASSERT_FALSE(flush.isRunning());
}

void test_a_flush_through_coffee_teaches_nothing() {
    CoolingFlush flush;
    flush.start(130, OFFSET, 10);
    flush.waterStopped(1000, 6.0f); // with an open group there is almost no pressure
    assertWaitsButTeachesNothing(flush, 1000);
}

void test_a_flush_that_was_stopped_teaches_nothing() {
    CoolingFlush flush;
    flush.start(130, OFFSET, 10);
    flush.disturb(9000);
    assertWaitsButTeachesNothing(flush, 9000);
}

void test_another_flush_right_after_it_teaches_nothing() {
    CoolingFlush flush;
    flush.start(130, OFFSET, 10);
    flush.waterStopped(10000, 0.5f);
    flush.disturb(15000);
    assertWaitsButTeachesNothing(flush, 10000);
}

void test_a_shot_without_a_cooling_flush_starts_no_waiting_time() {
    CoolingFlush flush;
    flush.disturb(1000);
    flush.waterStopped(2000, 0.5f);
    TEST_ASSERT_FALSE(flush.isRunning());
}

void test_the_thermometer_gets_time_to_catch_up() {
    // Until then the reading is still high and another cooling flush would be far too much.
    CoolingFlush flush;
    flush.start(130, OFFSET, 10);
    flush.update(5000, 129);
    flush.waterStopped(10000, 0.5f);
    flush.update(10000 + static_cast<uint32_t>(CoolingFlush::SETTLE_SECONDS * 1000) - 1000, 110);
    TEST_ASSERT_TRUE(flush.isRunning());
    TEST_ASSERT_TRUE(flush.update(10000 + static_cast<uint32_t>(CoolingFlush::SETTLE_SECONDS * 1000), 109));
    TEST_ASSERT_FALSE(flush.isRunning());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_boiler_at_brew_temperature_needs_no_cooling);
    RUN_TEST(test_a_hotter_boiler_needs_a_longer_flush);
    RUN_TEST(test_a_flush_never_empties_the_tank);
    RUN_TEST(test_no_brew_temperature_or_reading_gives_a_normal_flush);
    RUN_TEST(test_a_wrong_stored_value_is_not_used);
    RUN_TEST(test_a_few_flushes_teach_how_fast_this_boiler_cools);
    RUN_TEST(test_the_first_flush_of_a_heavy_boiler_is_too_short_rather_than_too_long);
    RUN_TEST(test_an_empty_tank_teaches_nothing);
    RUN_TEST(test_a_flush_through_coffee_teaches_nothing);
    RUN_TEST(test_a_flush_that_was_stopped_teaches_nothing);
    RUN_TEST(test_another_flush_right_after_it_teaches_nothing);
    RUN_TEST(test_a_shot_without_a_cooling_flush_starts_no_waiting_time);
    RUN_TEST(test_the_thermometer_gets_time_to_catch_up);
    return UNITY_END();
}
