// Unit tests: when does a cold machine get extra heat, how much and for how long?
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_warmup_boost.

#include <unity.h>

#include "display/util/WarmupBoost.h"

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

static constexpr float BREW = 93.0f;

struct Machine {
    WarmupBoost boost;
    float shown;
    float target = BREW;
    int minutes = 4;
    float degreesPerSecond = 0.8f;
    uint32_t now = 0xFFFFF000; // the clock starts again from 0 during the test

    explicit Machine(float shown) : shown(shown) { boost.arm(); }

    void run(float seconds) {
        for (int i = 0; i < seconds * 10; i++) {
            now += 100;
            const float setpoint = target + boost.extra(target);
            shown += shown < setpoint ? degreesPerSecond * 0.1f : shown > setpoint + 0.1f ? -0.002f : 0.0f;
            boost.update(now, shown, target, minutes);
        }
    }
};

void test_a_cold_machine_gets_extra_heat_for_the_chosen_time() {
    Machine machine(12);
    machine.run(1);
    TEST_ASSERT_TRUE(machine.boost.isRunning());
    TEST_ASSERT_EQUAL_FLOAT(15, machine.boost.extra(BREW));
    TEST_ASSERT_EQUAL(4, machine.boost.minutesLeft(machine.now, 4));
    machine.run(130); // hot now, and the time starts only here
    TEST_ASSERT_FLOAT_WITHIN(1, 108, machine.shown);
    machine.run(110);
    TEST_ASSERT_TRUE(machine.boost.isRunning());
    TEST_ASSERT_EQUAL(2, machine.boost.minutesLeft(machine.now, 4));
    machine.run(125);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    TEST_ASSERT_EQUAL_FLOAT(0, machine.boost.extra(BREW));
    TEST_ASSERT_EQUAL(0, machine.boost.minutesLeft(machine.now, 4));
}

void test_it_does_not_start_again_by_itself() {
    Machine machine(12);
    machine.run(400);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    machine.shown = 20;
    machine.run(5);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
}

void test_a_warm_machine_gets_no_extra_heat() {
    Machine machine(60);
    machine.run(5);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    machine.shown = 20; // cold water after a flush does not make it a cold machine
    machine.run(5);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
}

void test_switched_off_it_does_nothing() {
    Machine machine(12);
    machine.minutes = 0;
    machine.run(5);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    TEST_ASSERT_EQUAL_FLOAT(0, machine.boost.extra(BREW));
}

void test_switching_it_off_ends_it() {
    Machine machine(12);
    machine.run(60);
    TEST_ASSERT_TRUE(machine.boost.isRunning());
    machine.minutes = 0;
    machine.run(1);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
}

void test_it_can_be_stopped() {
    Machine machine(12);
    machine.run(60);
    machine.boost.stop();
    TEST_ASSERT_EQUAL_FLOAT(0, machine.boost.extra(BREW));
    machine.run(5);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    machine.boost.arm();
    machine.boost.stop(); // before the first measurement
    machine.shown = 12;
    machine.run(5);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
}

void test_no_extra_heat_for_a_low_temperature() {
    Machine tea(12);
    tea.target = 75;
    tea.run(5);
    TEST_ASSERT_FALSE(tea.boost.isRunning());
}

// The controller switches everything off at 170 °C on the boiler, and the offset of the thermometer comes on top of this.
void test_the_boiler_never_gets_hotter_than_the_limit() {
    WarmupBoost boost;
    boost.arm();
    boost.update(1000, 12, 105, 4);
    TEST_ASSERT_EQUAL_FLOAT(10, boost.extra(105));
    TEST_ASSERT_EQUAL_FLOAT(0, boost.extra(115));
    TEST_ASSERT_EQUAL_FLOAT(0, boost.extra(160));
}

void test_a_boiler_that_does_not_get_there_stops_after_ten_minutes() {
    Machine machine(12);
    machine.degreesPerSecond = 0.1f;
    machine.run(590);
    TEST_ASSERT_TRUE(machine.boost.isRunning());
    machine.run(20);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
}

// Coffee made now would burn, so the user has to be told until a flush or time has cooled the boiler.
void test_the_boiler_is_too_hot_until_it_has_cooled() {
    Machine machine(12);
    machine.run(60);
    TEST_ASSERT_FALSE(machine.boost.isTooHot());
    machine.run(310);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    TEST_ASSERT_TRUE(machine.boost.isTooHot());
    machine.shown = 98;
    machine.run(1);
    TEST_ASSERT_FALSE(machine.boost.isTooHot());
    machine.shown = 108; // steaming is something else
    machine.run(1);
    TEST_ASSERT_FALSE(machine.boost.isTooHot());
}

void test_switching_it_off_leaves_the_boiler_too_hot() {
    Machine machine(12);
    machine.run(150);
    machine.minutes = 0;
    machine.run(1);
    TEST_ASSERT_FALSE(machine.boost.isRunning());
    TEST_ASSERT_TRUE(machine.boost.isTooHot());
    machine.boost.stop();
    TEST_ASSERT_FALSE(machine.boost.isTooHot());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_cold_machine_gets_extra_heat_for_the_chosen_time);
    RUN_TEST(test_it_does_not_start_again_by_itself);
    RUN_TEST(test_a_warm_machine_gets_no_extra_heat);
    RUN_TEST(test_switched_off_it_does_nothing);
    RUN_TEST(test_switching_it_off_ends_it);
    RUN_TEST(test_it_can_be_stopped);
    RUN_TEST(test_no_extra_heat_for_a_low_temperature);
    RUN_TEST(test_the_boiler_never_gets_hotter_than_the_limit);
    RUN_TEST(test_a_boiler_that_does_not_get_there_stops_after_ten_minutes);
    RUN_TEST(test_the_boiler_is_too_hot_until_it_has_cooled);
    RUN_TEST(test_switching_it_off_leaves_the_boiler_too_hot);
    return UNITY_END();
}
