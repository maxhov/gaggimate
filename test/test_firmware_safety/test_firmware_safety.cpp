// The safety net of the controller board: when must the heater, pump and valve switch off, and stay off?
// Runs the real controller code of a GaggiMate Pro Rev 1.1 with a simulated boiler. Changes nothing in that code.

#include <unity.h>

#include "FakeBoard.h"
#include "FakeParts.h"
#include "display/util/HeatingCheck.h"

#include "Autotune/Autotune.cpp"
#include "SimplePID/SimplePID.cpp"
#include "peripherals/DigitalInput.cpp"
#include "peripherals/Heater.cpp"
#include "peripherals/HeaterCoordinator.cpp"
#define noreturn maybe_unused // only on the definition, which newer compilers refuse
#include "peripherals/Max31855Thermocouple.cpp"
#undef noreturn
#include "peripherals/SimplePump.cpp"
#include "peripherals/SimpleRelay.cpp"

#include "GaggiMateController.cpp"

// Declared but never defined in the firmware, whose compiler optimises them away.
void Pump::setup() {}
void Pump::loop() {}
void Pump::setPower(float) {}
float *Pump::getPumpPowerPtr() { return nullptr; }
float TemperatureSensor::read() { return 0; }
bool TemperatureSensor::isErrorState() { return true; }
void TemperatureSensor::setup() {}

constexpr float ROOM = 21.0f;
constexpr float BREW = 93.0f;

struct Machine {
    float metal = ROOM;  // where the heater is
    float boiler = ROOM; // where the thermocouple is, follows with a delay
    float hottest = ROOM;
    bool sensorFollowsBoiler = true;
    bool displayAlive = true;
    float heatCapacity = 1200.0f; // J/K
    uint64_t heaterOnMs = 0;
    std::unique_ptr<GaggiMateController> controller;

    Machine() {
        board::reset();
        board::boardIdMilliVolts = 450; // Pro Rev 1.1
        MAX31855::status = STATUS_OK;
        MAX31855::measured = ROOM;
        board::every(10, [this]() { heatBoiler(0.01f); });
        controller = std::make_unique<GaggiMateController>("test");
        controller->setup();
        board::every(2000, [this]() { // PING_INTERVAL of the display
            if (displayAlive)
                link().ping();
        });
    }

    // 1370 W boiler that takes about a minute to reach brew temperature.
    void heatBoiler(float seconds) {
        heaterOnMs += heaterOn() ? 10 : 0;
        const float watts = (heaterOn() ? 1370.0f : 0.0f) - 0.8f * (metal - ROOM);
        metal += watts / heatCapacity * seconds;
        boiler += (metal - boiler) / 4.0f * seconds;
        hottest = std::max(hottest, boiler);
        if (sensorFollowsBoiler)
            MAX31855::measured = boiler;
    }

    static GaggiMateServer &link() { return *GaggiMateServer::instance; }
    static DimmedPump &pump() { return *DimmedPump::instance; }
    static bool heaterOn() { return board::outputs[GM_PRO_REV_11.heaterPin] == HIGH; }
    static bool valveOpen() { return board::outputs[GM_PRO_REV_11.valvePin] == GM_PRO_REV_11.valveOn; }
    static bool altOn() { return board::outputs[GM_PRO_REV_11.altPin] == GM_PRO_REV_11.altOn; }

    void run(float seconds) {
        for (float t = 0; t < seconds; t += 0.25f)
            controller->loop(); // waits 250 ms itself
    }

    // Seconds the heater was on in the given time.
    float heatingDuring(float seconds) {
        const uint64_t before = heaterOnMs;
        run(seconds);
        return static_cast<float>(heaterOnMs - before) / 1000.0f;
    }

    void heatTo(float temperature) {
        gm::HeaterSettings settings = gaggimate_HeaterSettings_init_zero;
        settings.kp = 58.397f; // DEFAULT_PID of the display
        settings.ki = 1.027f;
        settings.kd = 249.055f;
        link().heaterSettings(settings);
        link().boiler(0, BoilerControlMode::Temperature, temperature);
    }

    void startShot() {
        heatTo(BREW);
        link().relay(0, true);
        link().relay(1, true);
        link().pump(0, PumpControlMode::Pressure, 0, 9, 3);
        run(1);
        TEST_ASSERT_TRUE(valveOpen());
        TEST_ASSERT_TRUE(altOn());
        TEST_ASSERT_TRUE(pump().isRunning());
        TEST_ASSERT_GREATER_THAN_FLOAT(0.5f, heatingDuring(1));
    }

    void assertAllOff(float seconds = 10) {
        TEST_ASSERT_FALSE_MESSAGE(heaterOn(), "heater");
        TEST_ASSERT_FALSE_MESSAGE(pump().isRunning(), "pump");
        TEST_ASSERT_FALSE_MESSAGE(valveOpen(), "valve");
        TEST_ASSERT_FALSE_MESSAGE(altOn(), "alt relay");
        TEST_ASSERT_EQUAL_FLOAT_MESSAGE(0, heatingDuring(seconds), "heater came back on");
    }

    void assertStaysOffWhateverTheDisplayAsks() {
        heatTo(BREW);
        link().relay(0, true);
        link().relay(1, false);
        link().pump(0, PumpControlMode::Power, 100, 0, 0);
        link().autotune(60, 6, 1370);
        assertAllOff();
    }

    int errorCount(int code) const { return std::count(link().errors.begin(), link().errors.end(), code); }
};

void test_everything_is_off_until_the_display_asks_for_heat() {
    Machine machine;
    machine.assertAllOff(30);
}

void test_boiler_reaches_and_keeps_the_temperature() {
    Machine machine;
    machine.heatTo(BREW);
    machine.run(240);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, BREW, machine.boiler);
    for (int i = 0; i < 60; i++) {
        machine.run(1);
        TEST_ASSERT_FLOAT_WITHIN(1.0f, BREW, machine.boiler);
    }
    TEST_ASSERT_LESS_THAN_FLOAT(BREW + 10, machine.hottest);
    TEST_ASSERT_EQUAL(0, machine.link().errors.size());
}

void test_heater_stops_at_setpoint_zero() {
    Machine machine;
    machine.startShot();
    machine.link().boiler(0, BoilerControlMode::Temperature, 0);
    machine.run(0.25f);
    TEST_ASSERT_EQUAL_FLOAT(0, machine.heatingDuring(10));
}

void test_lost_link_switches_everything_off_after_21_seconds() {
    Machine machine;
    machine.startShot();
    machine.displayAlive = false;
    machine.link().ping();
    machine.run(20);
    TEST_ASSERT_TRUE(machine.valveOpen()); // a short interruption does not end the shot on the controller
    machine.run(1.5f);
    machine.assertAllOff();
    TEST_ASSERT_EQUAL(1, machine.link().disconnects);
}

void test_returning_display_must_ask_again_after_a_lost_link() {
    Machine machine;
    machine.startShot();
    machine.displayAlive = false;
    machine.run(25);
    machine.displayAlive = true;
    machine.run(3);
    machine.assertAllOff();
    machine.heatTo(BREW);
    TEST_ASSERT_GREATER_THAN_FLOAT(1.0f, machine.heatingDuring(5));
}

void test_new_link_gets_time_to_start() {
    Machine machine;
    machine.startShot();
    machine.displayAlive = false;
    machine.run(18);
    machine.link().connection(true);
    machine.run(18);
    TEST_ASSERT_EQUAL(0, machine.link().disconnects);
    machine.run(4);
    machine.assertAllOff();
}

void test_overheating_switches_everything_off_for_good() {
    Machine machine;
    machine.startShot();
    machine.sensorFollowsBoiler = false;
    MAX31855::measured = 180;
    machine.run(15);
    machine.assertAllOff();
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_RUNAWAY));

    MAX31855::measured = 60; // cooled down
    machine.run(30);
    machine.assertStaysOffWhateverTheDisplayAsks();
}

void test_lost_link_does_not_clear_an_error() {
    // Too hot for autotune only: here the thermometer sees nothing wrong, so the controller must remember it itself.
    Machine machine;
    machine.sensorFollowsBoiler = false;
    machine.link().autotune(120, 6, 1370);
    machine.run(2);
    MAX31855::measured = 140;
    machine.run(8);
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_RUNAWAY));
    MAX31855::measured = 60;
    machine.displayAlive = false;
    machine.run(25);
    machine.displayAlive = true;
    machine.run(3);
    machine.assertStaysOffWhateverTheDisplayAsks();
}

void test_new_display_link_hears_about_an_earlier_error() {
    Machine machine;
    machine.startShot();
    MAX31855::status = STATUS_OPEN_CIRCUIT;
    machine.run(5);
    machine.link().errors.clear();
    machine.link().connection(true);
    machine.run(1);
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_RUNAWAY));
}

void test_broken_thermometer_switches_everything_off_within_3_seconds() {
    Machine machine;
    machine.startShot();
    MAX31855::status = STATUS_OPEN_CIRCUIT;
    machine.run(3);
    machine.assertAllOff();
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_RUNAWAY));
    MAX31855::status = STATUS_OK;
    machine.run(10);
    machine.assertStaysOffWhateverTheDisplayAsks();
}

void test_occasional_wrong_reading_is_ignored() {
    Machine machine;
    machine.heatTo(BREW);
    int reading = 0;
    board::every(MAX31855_UPDATE_INTERVAL, [&]() { MAX31855::status = ++reading % 4 == 0 ? STATUS_OPEN_CIRCUIT : STATUS_OK; });
    machine.run(240);
    TEST_ASSERT_EQUAL(0, machine.link().errors.size());
    TEST_ASSERT_FLOAT_WITHIN(1.0f, BREW, machine.boiler);
}

void test_no_heat_without_a_thermometer() {
    Machine machine;
    machine.sensorFollowsBoiler = false;
    MAX31855::status = STATUS_OPEN_CIRCUIT;
    machine.controller = nullptr;
    board::tasks.clear();
    machine.controller = std::make_unique<GaggiMateController>("test");
    machine.controller->setup();
    machine.heatTo(BREW);
    machine.run(10);
    TEST_ASSERT_EQUAL(LOW, board::outputs[GM_PRO_REV_11.heaterPin]);
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_RUNAWAY));
}

void test_update_starts_with_everything_off() {
    Machine machine;
    machine.startShot();
    machine.link().updateStart();
    machine.link().updating = true;
    machine.assertStaysOffWhateverTheDisplayAsks();
    machine.link().updating = false;
    machine.assertAllOff();
}

void test_unknown_boiler_pump_or_relay_is_ignored() {
    Machine machine;
    machine.link().boiler(1, BoilerControlMode::Temperature, BREW);
    machine.link().boiler(0, BoilerControlMode::Pressure, 9);
    machine.link().pump(1, PumpControlMode::Power, 100, 0, 0);
    machine.link().relay(4, true);
    machine.assertAllOff();
}

void test_autotune_measures_the_boiler_and_reports_the_result() {
    Machine machine;
    machine.run(10); // the thermometer settles after power-on
    machine.link().autotune(120, 6, 1370);
    machine.run(125);
    TEST_ASSERT_EQUAL(0, machine.link().errors.size());
    TEST_ASSERT_EQUAL(1, machine.link().autotuneResults.size());
    for (float gain : machine.link().autotuneResults[0])
        TEST_ASSERT_GREATER_THAN_FLOAT(0, gain);
    TEST_ASSERT_LESS_THAN_FLOAT(MAX_AUTOTUNE_TEMP, machine.hottest);
    machine.assertAllOff();
}

void test_autotune_gives_up_when_the_boiler_does_not_warm_up() {
    Machine machine;
    machine.sensorFollowsBoiler = false;
    machine.link().autotune(30, 6, 1370);
    machine.run(40); // measures the resting temperature first
    TEST_ASSERT_EQUAL(0, machine.link().autotuneResults.size());
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_AUTOTUNE_TIMEOUT));
    machine.assertAllOff();
}

void test_autotune_stops_when_it_gets_too_hot() {
    Machine machine;
    machine.sensorFollowsBoiler = false;
    machine.link().autotune(120, 6, 1370);
    machine.run(2);
    MAX31855::measured = 140;
    machine.run(8);
    TEST_ASSERT_EQUAL(0, machine.link().autotuneResults.size());
    TEST_ASSERT_EQUAL(1, machine.errorCount(ERROR_CODE_RUNAWAY));
    machine.assertStaysOffWhateverTheDisplayAsks();
}

void test_autotune_stops_with_a_broken_thermometer() {
    Machine machine;
    machine.link().autotune(120, 6, 1370);
    machine.run(2);
    MAX31855::status = STATUS_OPEN_CIRCUIT;
    machine.run(4);
    TEST_ASSERT_EQUAL(0, machine.link().autotuneResults.size());
    machine.assertStaysOffWhateverTheDisplayAsks();
}

void test_autotune_stops_with_a_lost_link() {
    Machine machine;
    machine.sensorFollowsBoiler = false;
    machine.link().autotune(120, 6, 1370);
    machine.displayAlive = false;
    machine.run(10);
    TEST_ASSERT_TRUE(machine.heaterOn());
    machine.run(12);
    machine.assertAllOff(120);
    TEST_ASSERT_EQUAL(0, machine.link().autotuneResults.size());
}

// The check that runs on the display, with the values this controller really sends.
struct CheckedMachine : Machine {
    HeatingCheck check;
    bool alarm = false;

    CheckedMachine() {
        heatCapacity = 640.0f; // gets warm as fast as a real Gaggia Classic E24
        board::every(250, [this]() {
            const auto &sensor = link().lastSensorData.content.sensor;
            if (!alarm && check.update(millis(), sensor.boilers[0].temperature, sensor.boilers[0].power, sensor.pump_power > 0)) {
                alarm = true;
                link().boiler(0, BoilerControlMode::Temperature, 0);
            }
        });
    }

    void loosenThermometer() {
        sensorFollowsBoiler = false;
        board::every(100, []() { MAX31855::measured += (ROOM + 10 - MAX31855::measured) * 0.1f / 15; }); // cools in the air
    }
};

void test_display_check_accepts_a_healthy_machine() {
    CheckedMachine machine;
    machine.heatTo(BREW);
    machine.run(600);
    machine.metal = machine.boiler = 40; // filled with cold water
    machine.run(300);
    machine.heatTo(145);
    machine.run(600);
    TEST_ASSERT_FALSE(machine.alarm);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 145.0f, machine.boiler);
}

void test_display_check_stops_the_heater_when_the_thermometer_is_loose_from_the_start() {
    CheckedMachine machine;
    machine.loosenThermometer();
    machine.heatTo(BREW);
    machine.run(60);
    TEST_ASSERT_TRUE(machine.alarm);
    machine.assertAllOff(60);
    TEST_ASSERT_LESS_THAN_FLOAT(BREW + 10, machine.hottest);
    TEST_ASSERT_EQUAL(0, machine.link().errors.size()); // the controller itself sees nothing wrong
}

void test_display_check_stops_the_heater_when_the_thermometer_comes_off_a_hot_boiler() {
    CheckedMachine machine;
    machine.heatTo(BREW);
    machine.run(600);
    machine.loosenThermometer();
    machine.run(60);
    TEST_ASSERT_TRUE(machine.alarm);
    machine.assertAllOff(60);
    TEST_ASSERT_LESS_THAN_FLOAT(160, machine.hottest); // a good thermometer makes the controller stop at 170
}

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_everything_is_off_until_the_display_asks_for_heat);
    RUN_TEST(test_boiler_reaches_and_keeps_the_temperature);
    RUN_TEST(test_heater_stops_at_setpoint_zero);
    RUN_TEST(test_lost_link_switches_everything_off_after_21_seconds);
    RUN_TEST(test_returning_display_must_ask_again_after_a_lost_link);
    RUN_TEST(test_new_link_gets_time_to_start);
    RUN_TEST(test_overheating_switches_everything_off_for_good);
    RUN_TEST(test_lost_link_does_not_clear_an_error);
    RUN_TEST(test_new_display_link_hears_about_an_earlier_error);
    RUN_TEST(test_broken_thermometer_switches_everything_off_within_3_seconds);
    RUN_TEST(test_occasional_wrong_reading_is_ignored);
    RUN_TEST(test_no_heat_without_a_thermometer);
    RUN_TEST(test_update_starts_with_everything_off);
    RUN_TEST(test_unknown_boiler_pump_or_relay_is_ignored);
    RUN_TEST(test_autotune_measures_the_boiler_and_reports_the_result);
    RUN_TEST(test_autotune_gives_up_when_the_boiler_does_not_warm_up);
    RUN_TEST(test_autotune_stops_when_it_gets_too_hot);
    RUN_TEST(test_autotune_stops_with_a_broken_thermometer);
    RUN_TEST(test_autotune_stops_with_a_lost_link);
    RUN_TEST(test_display_check_accepts_a_healthy_machine);
    RUN_TEST(test_display_check_stops_the_heater_when_the_thermometer_is_loose_from_the_start);
    RUN_TEST(test_display_check_stops_the_heater_when_the_thermometer_comes_off_a_hot_boiler);
    return UNITY_END();
}
