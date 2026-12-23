// Unit tests: which brightness the screen gets in each machine state (burn-in protection).
// Host-side, no ESP32/Arduino runtime — pio test -e native -f test_screen_brightness.

#include <unity.h>

#include "display/ui/utils/screen_brightness.h"

void setUp() { /* no shared fixture state */ }
void tearDown() { /* no shared fixture state */ }

static BrightnessSettings settings() {
    BrightnessSettings s;
    s.main = 16;
    s.standby = 0;
    s.standbyTimeoutMs = 60000;
    s.idle = 4;
    s.idleTimeoutMs = 120000;
    return s;
}

static BrightnessState brewScreen(uint32_t untouchedMs, uint32_t inactiveMs) {
    BrightnessState s;
    s.amoled = true;
    s.sinceTouchMs = untouchedMs;
    s.sinceActionMs = inactiveMs;
    return s;
}

static BrightnessState standbyScreen(uint32_t shownMs, uint32_t untouchedMs) {
    BrightnessState s;
    s.amoled = true;
    s.standbyScreen = true;
    s.sinceStandbyMs = shownMs;
    s.sinceTouchMs = untouchedMs;
    s.sinceActionMs = shownMs;
    return s;
}

static constexpr uint32_t LONG = 3600000;

// --- standby ----------------------------------------------------------------

void test_standby_stays_lit_until_the_timeout() {
    TEST_ASSERT_EQUAL(16, screenBrightness(standbyScreen(59999, LONG), settings()));
}

void test_standby_goes_black_after_the_timeout() {
    TEST_ASSERT_EQUAL(0, screenBrightness(standbyScreen(60000, LONG), settings()));
}

void test_standby_uses_the_configured_brightness() {
    BrightnessSettings cfg = settings();
    cfg.standby = 8;
    TEST_ASSERT_EQUAL(8, screenBrightness(standbyScreen(60000, LONG), cfg));
}

void test_touch_lights_a_black_standby_screen() { TEST_ASSERT_EQUAL(16, screenBrightness(standbyScreen(LONG, 0), settings())); }

void test_standby_works_the_same_on_lcd() {
    BrightnessState state = standbyScreen(LONG, LONG);
    state.amoled = false;
    TEST_ASSERT_EQUAL(0, screenBrightness(state, settings()));
}

// The machine puts itself into standby while nobody is there: that must not light the screen again.
void test_automatic_standby_does_not_relight_a_dimmed_screen() {
    BrightnessState state = standbyScreen(0, LONG);
    state.enteredDimmed = true;
    TEST_ASSERT_EQUAL(4, screenBrightness(state, settings()));
    state.sinceStandbyMs = 60000;
    TEST_ASSERT_EQUAL(0, screenBrightness(state, settings()));
}

void test_touch_lights_standby_that_was_entered_dimmed() {
    BrightnessState state = standbyScreen(30000, 0);
    state.enteredDimmed = true;
    TEST_ASSERT_EQUAL(16, screenBrightness(state, settings()));
}

void test_unused_standby_is_not_brighter_than_idle() {
    BrightnessSettings cfg = settings();
    cfg.standby = 8;
    TEST_ASSERT_EQUAL(4, screenBrightness(standbyScreen(120000, LONG), cfg));
    cfg.idleTimeoutMs = 0; // dimming switched off
    TEST_ASSERT_EQUAL(8, screenBrightness(standbyScreen(120000, LONG), cfg));
}

void test_lcd_standby_ignores_the_idle_settings() {
    BrightnessSettings cfg = settings();
    cfg.standby = 8;
    BrightnessState state = standbyScreen(LONG, LONG);
    state.amoled = false;
    state.enteredDimmed = true;
    TEST_ASSERT_EQUAL(8, screenBrightness(state, cfg));
}

// --- messages on the standby screen -------------------------------------------

void test_error_is_never_black() {
    BrightnessState state = standbyScreen(LONG, LONG);
    state.fault = true;
    TEST_ASSERT_EQUAL(8, screenBrightness(state, settings()));
}

void test_new_error_shows_at_full_brightness() {
    BrightnessState state = standbyScreen(0, LONG);
    state.fault = true;
    TEST_ASSERT_EQUAL(16, screenBrightness(state, settings()));
}

void test_error_keeps_a_brighter_standby_setting() {
    BrightnessSettings cfg = settings();
    cfg.standby = 12;
    BrightnessState state = standbyScreen(LONG, LONG);
    state.fault = true;
    TEST_ASSERT_EQUAL(12, screenBrightness(state, cfg));
}

void test_error_stays_readable_with_a_low_main_brightness() {
    BrightnessSettings cfg = settings();
    BrightnessState fresh = standbyScreen(0, LONG);
    BrightnessState old = standbyScreen(LONG, LONG);
    fresh.fault = old.fault = true;
    for (int main : {0, 2}) {
        cfg.main = main;
        TEST_ASSERT_EQUAL(8, screenBrightness(fresh, cfg));
        TEST_ASSERT_EQUAL(8, screenBrightness(old, cfg));
    }
}

void test_main_brightness_zero_does_not_black_out_the_screen() {
    BrightnessSettings cfg = settings();
    cfg.main = 0;
    TEST_ASSERT_EQUAL(1, screenBrightness(brewScreen(0, 0), cfg));
    TEST_ASSERT_EQUAL(1, screenBrightness(brewScreen(LONG, LONG), cfg));
}

void test_update_and_autotune_stay_lit() {
    BrightnessState state = standbyScreen(LONG, LONG);
    state.busy = true;
    TEST_ASSERT_EQUAL(16, screenBrightness(state, settings()));
}

// --- idle dimming -------------------------------------------------------------

void test_unused_screen_dims_after_the_idle_timeout() {
    TEST_ASSERT_EQUAL(16, screenBrightness(brewScreen(119999, 119999), settings()));
    TEST_ASSERT_EQUAL(4, screenBrightness(brewScreen(120000, 120000), settings()));
}

void test_touch_restores_a_dimmed_screen() { TEST_ASSERT_EQUAL(16, screenBrightness(brewScreen(0, LONG), settings())); }

void test_machine_action_restores_a_dimmed_screen() { TEST_ASSERT_EQUAL(16, screenBrightness(brewScreen(LONG, 0), settings())); }

void test_running_process_stays_lit() {
    BrightnessState state = brewScreen(LONG, LONG);
    state.busy = true;
    TEST_ASSERT_EQUAL(16, screenBrightness(state, settings()));
}

void test_idle_timeout_zero_disables_dimming() {
    BrightnessSettings cfg = settings();
    cfg.idleTimeoutMs = 0;
    TEST_ASSERT_EQUAL(16, screenBrightness(brewScreen(LONG, LONG), cfg));
}

void test_lcd_does_not_dim_when_idle() {
    BrightnessState state = brewScreen(LONG, LONG);
    state.amoled = false;
    TEST_ASSERT_EQUAL(16, screenBrightness(state, settings()));
}

void test_idle_is_never_brighter_than_main() {
    BrightnessSettings cfg = settings();
    cfg.main = 2;
    TEST_ASSERT_EQUAL(2, screenBrightness(brewScreen(LONG, LONG), cfg));
}

// --- the tap that wakes a dimmed screen ----------------------------------------

void test_first_tap_on_a_dimmed_screen_only_wakes_it() {
    TEST_ASSERT_TRUE(tapOnlyWakes(brewScreen(LONG, LONG), settings()));
    TEST_ASSERT_FALSE(tapOnlyWakes(brewScreen(0, LONG), settings()));
}

void test_tap_works_at_once_when_the_screen_did_not_get_darker() {
    BrightnessSettings cfg = settings();
    cfg.main = 4; // same as idle
    TEST_ASSERT_FALSE(tapOnlyWakes(brewScreen(LONG, LONG), cfg));
    cfg.main = 2; // darker than idle
    TEST_ASSERT_FALSE(tapOnlyWakes(brewScreen(LONG, LONG), cfg));
    cfg.main = 0; // shown as 1
    cfg.idle = 1;
    TEST_ASSERT_FALSE(tapOnlyWakes(brewScreen(LONG, LONG), cfg));
}

void test_first_tap_on_a_black_standby_screen_only_lights_it() {
    TEST_ASSERT_TRUE(tapOnlyWakes(standbyScreen(LONG, LONG), settings()));
    BrightnessState lcd = standbyScreen(LONG, LONG);
    lcd.amoled = false;
    TEST_ASSERT_TRUE(tapOnlyWakes(lcd, settings()));
}

// The web UI saves an empty timeout as 0. Every tap would then only light the screen and never wake the machine.
void test_tap_lights_standby_long_enough_for_a_second_tap() {
    BrightnessSettings cfg = settings();
    cfg.standbyTimeoutMs = 0;
    TEST_ASSERT_TRUE(tapOnlyWakes(standbyScreen(LONG, LONG), cfg));
    TEST_ASSERT_EQUAL(16, screenBrightness(standbyScreen(LONG, 2000), cfg));
    TEST_ASSERT_FALSE(tapOnlyWakes(standbyScreen(LONG, 2000), cfg));
}

void test_tap_on_a_lit_standby_screen_wakes_the_machine() {
    TEST_ASSERT_FALSE(tapOnlyWakes(standbyScreen(59999, LONG), settings()));
    TEST_ASSERT_FALSE(tapOnlyWakes(standbyScreen(LONG, 0), settings()));
    BrightnessSettings cfg = settings();
    cfg.standby = cfg.main; // standby never gets darker
    cfg.idleTimeoutMs = 0;
    TEST_ASSERT_FALSE(tapOnlyWakes(standbyScreen(LONG, LONG), cfg));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_standby_stays_lit_until_the_timeout);
    RUN_TEST(test_standby_goes_black_after_the_timeout);
    RUN_TEST(test_standby_uses_the_configured_brightness);
    RUN_TEST(test_touch_lights_a_black_standby_screen);
    RUN_TEST(test_standby_works_the_same_on_lcd);
    RUN_TEST(test_error_is_never_black);
    RUN_TEST(test_new_error_shows_at_full_brightness);
    RUN_TEST(test_error_keeps_a_brighter_standby_setting);
    RUN_TEST(test_error_stays_readable_with_a_low_main_brightness);
    RUN_TEST(test_main_brightness_zero_does_not_black_out_the_screen);
    RUN_TEST(test_automatic_standby_does_not_relight_a_dimmed_screen);
    RUN_TEST(test_touch_lights_standby_that_was_entered_dimmed);
    RUN_TEST(test_unused_standby_is_not_brighter_than_idle);
    RUN_TEST(test_lcd_standby_ignores_the_idle_settings);
    RUN_TEST(test_update_and_autotune_stay_lit);
    RUN_TEST(test_unused_screen_dims_after_the_idle_timeout);
    RUN_TEST(test_touch_restores_a_dimmed_screen);
    RUN_TEST(test_machine_action_restores_a_dimmed_screen);
    RUN_TEST(test_running_process_stays_lit);
    RUN_TEST(test_idle_timeout_zero_disables_dimming);
    RUN_TEST(test_lcd_does_not_dim_when_idle);
    RUN_TEST(test_idle_is_never_brighter_than_main);
    RUN_TEST(test_first_tap_on_a_dimmed_screen_only_wakes_it);
    RUN_TEST(test_tap_works_at_once_when_the_screen_did_not_get_darker);
    RUN_TEST(test_first_tap_on_a_black_standby_screen_only_lights_it);
    RUN_TEST(test_tap_lights_standby_long_enough_for_a_second_tap);
    RUN_TEST(test_tap_on_a_lit_standby_screen_wakes_the_machine);
    return UNITY_END();
}
