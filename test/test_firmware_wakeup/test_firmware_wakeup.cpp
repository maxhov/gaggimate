// The automatic wake-up, which switches the heater on while nobody is there: only at the chosen time and on the chosen days.

#include <unity.h>

#include "FakeBoard.h"

#define Settings RealSettings // only the schedules are needed
#include <display/core/Settings.h>
#undef Settings
#include <display/core/PluginManager.cpp>
#include <display/core/zones.h>

struct Settings {
    bool enabled = true;
    std::vector<AutoWakeupSchedule> schedules;
    bool isAutoWakeupEnabled() const { return enabled; }
    std::vector<AutoWakeupSchedule> getAutoWakeupSchedules() const { return schedules; }
};

static time_t startTime;
static time_t fakeTime(time_t *out) {
    const time_t now = startTime + static_cast<time_t>(board::nowUs / 1000000);
    if (out != nullptr)
        *out = now;
    return now;
}

#define CONTROLLER_H
class Controller {
  public:
    Settings settings;
    int mode = MODE_STANDBY;
    std::vector<std::string> wakeUps;

    Settings &getSettings() { return settings; }
    int getMode() const { return mode; }
    void setMode(int newMode) {
        mode = newMode;
        const time_t now = fakeTime(nullptr);
        char text[20];
        strftime(text, sizeof(text), "%a %d %H:%M", localtime(&now));
        wakeUps.push_back(text);
    }
};

#define time(out) fakeTime(out)
#include <display/plugins/AutoWakeupPlugin.cpp>
#undef time

static AutoWakeupSchedule schedule(const char *time, const char *days = "1111111") {
    AutoWakeupSchedule result(time);
    for (int i = 0; i < 7; i++)
        result.days[i] = days[i] == '1';
    return result;
}

struct Machine {
    Controller controller;
    PluginManager plugins;
    AutoWakeupPlugin wakeUp;

    explicit Machine(const char *start, std::vector<AutoWakeupSchedule> schedules) {
        setenv("TZ", resolve_timezone("Europe/Amsterdam"), 1);
        tzset();
        struct tm local{};
        strptime(start, "%Y-%m-%d %H:%M:%S", &local);
        local.tm_isdst = -1;
        startTime = mktime(&local) - static_cast<time_t>(board::nowUs / 1000000);
        controller.settings.schedules = std::move(schedules);
        wakeUp.setup(&controller, &plugins);
    }

    // The machine goes back to standby after some minutes, like the real one.
    void run(float hours, int standbyAfterMinutes = 30, uint32_t loopMs = 700) {
        const unsigned long start = millis();
        unsigned long wokeAt = 0;
        while (millis() - start < hours * 3600000) {
            wakeUp.loop();
            if (controller.mode == MODE_STANDBY)
                wokeAt = millis();
            else if (millis() - wokeAt >= standbyAfterMinutes * 60000UL)
                controller.mode = MODE_STANDBY;
            delay(loopMs);
        }
    }

    void assertWakeUps(const std::vector<std::string> &expected) const {
        std::string all, wanted;
        for (const auto &wakeUp : controller.wakeUps)
            all += wakeUp + ", ";
        for (const auto &wakeUp : expected)
            wanted += wakeUp + ", ";
        TEST_ASSERT_EQUAL_STRING(wanted.c_str(), all.c_str());
    }
};

// 2026-12-21 is a Monday.
void test_wakes_up_on_the_chosen_days_only() {
    Machine machine("2026-12-21 00:00:00",
                    {schedule("06:45", "1111100"), schedule("09:30", "0000010"), schedule("10:15", "0000001")});
    machine.run(7 * 24);
    machine.assertWakeUps(
        {"Mon 21 06:45", "Tue 22 06:45", "Wed 23 06:45", "Thu 24 06:45", "Fri 25 06:45", "Sat 26 09:30", "Sun 27 10:15"});
}

void test_can_wake_up_more_than_once_a_day() {
    Machine machine("2026-12-21 12:00:00", {schedule("16:00"), schedule("07:00"), schedule("00:00"), schedule("23:59")});
    machine.run(24, 0);
    machine.assertWakeUps({"Mon 21 16:00", "Mon 21 23:59", "Tue 22 00:00", "Tue 22 07:00"});
}

void test_stays_off_when_switched_off_right_after_waking_up() {
    Machine machine("2026-12-21 06:59:00", {schedule("07:00")});
    machine.run(1, 0);
    machine.assertWakeUps({"Mon 21 07:00"});
    TEST_ASSERT_EQUAL(MODE_STANDBY, machine.controller.mode);
}

void test_leaves_a_machine_in_use_alone() {
    Machine machine("2026-12-21 06:00:00", {schedule("07:00")});
    machine.controller.mode = MODE_STEAM;
    machine.run(2, 1000);
    machine.assertWakeUps({});
    TEST_ASSERT_EQUAL(MODE_STEAM, machine.controller.mode);
}

void test_does_not_wake_up_when_disabled_or_without_schedules() {
    Machine off("2026-12-21 06:00:00", {schedule("07:00")});
    off.controller.settings.enabled = false;
    off.run(24);
    off.assertWakeUps({});
    Machine empty("2026-12-21 06:00:00", {});
    empty.run(24);
    empty.assertWakeUps({});
}

// Without internet the clock starts at 1970 and says nothing about the real time.
void test_does_not_wake_up_while_the_clock_is_not_set() {
    Machine machine("1970-01-01 06:00:00", {schedule("07:00")});
    machine.run(24);
    machine.assertWakeUps({});
}

void test_keeps_the_local_time_when_summer_time_starts_and_ends() {
    Machine spring("2026-03-28 12:00:00", {schedule("07:00")});
    spring.run(48);
    spring.assertWakeUps({"Sun 29 07:00", "Mon 30 07:00"});
    Machine autumn("2026-10-24 12:00:00", {schedule("07:00")});
    autumn.run(48);
    autumn.assertWakeUps({"Sun 25 07:00", "Mon 26 07:00"});
}

// The display is sometimes busy for a while, such as when it searches for the controller.
void test_does_not_miss_the_minute_when_the_display_is_busy() {
    std::vector<AutoWakeupSchedule> everyMinute;
    for (int minute = 0; minute < 60; minute++) {
        char time[6];
        snprintf(time, sizeof(time), "07:%02d", minute);
        everyMinute.push_back(schedule(time));
    }
    Machine machine("2026-12-21 06:59:10", everyMinute);
    machine.run(1.1f, 0, 14000);
    TEST_ASSERT_EQUAL(60, machine.controller.wakeUps.size());
}

void setUp() { board::reset(); }
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_wakes_up_on_the_chosen_days_only);
    RUN_TEST(test_can_wake_up_more_than_once_a_day);
    RUN_TEST(test_stays_off_when_switched_off_right_after_waking_up);
    RUN_TEST(test_leaves_a_machine_in_use_alone);
    RUN_TEST(test_does_not_wake_up_when_disabled_or_without_schedules);
    RUN_TEST(test_does_not_wake_up_while_the_clock_is_not_set);
    RUN_TEST(test_keeps_the_local_time_when_summer_time_starts_and_ends);
    RUN_TEST(test_does_not_miss_the_minute_when_the_display_is_busy);
    return UNITY_END();
}
