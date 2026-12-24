// The link between the display and the controller: does every command arrive, once and in the right order, also when the
// radio is bad? Runs the real code of both sides with a fake radio between them.

#include <unity.h>

#include "FakeBoard.h"
#include "FakeRadio.h"
#include <random>

#include "Endpoint.cpp"
#include "GaggiMateClient.cpp"
#undef LOG_TAG
#include "GaggiMateServer.cpp"
#include "LinkSelector.cpp"

struct Link {
    Radio radio;
    GaggiMateClient display;
    GaggiMateServer controller;

    // What the controller was told last, and everything it was told.
    float boiler = -1;
    bool valve = false;
    std::vector<float> boilers;
    std::vector<bool> valves;
    int pings = 0, tares = 0;
    // What the display was told.
    int infos = 0, sendFailures = 0;
    std::vector<bool> buttons;
    std::vector<int> errors;
    float temperature = -1;

    Link() {
        controller.onPing([this]() { pings++; });
        controller.onTare([this]() { tares++; });
        controller.onBoilerControl([this](uint8_t, BoilerControlMode, float setpoint) {
            boiler = setpoint;
            boilers.push_back(setpoint);
        });
        controller.onRelayControl([this](uint8_t, bool open) {
            valve = open;
            valves.push_back(open);
        });
        display.onSystemInfo([this](const char *, const char *, uint32_t, bool, bool, bool, bool, bool,
                                    const std::vector<uint32_t> &) { infos++; });
        display.onButtonState([this](uint8_t, bool pressed) { buttons.push_back(pressed); });
        display.onError([this](int code) { errors.push_back(code); });
        display.onSensorData([this](float t, float, float, float, float, float, float, float, float) { temperature = t; });
        display.onSendFailed([this]() { sendFailures++; });

        gm::DeviceCapabilities capabilities = gaggimate_Capabilities_init_zero;
        capabilities.pressure = true;
        controller.init("controller", "GaggiMate Pro Rev 1.1", "v1.10.0", capabilities);
        display.init("display");
        radio.start();
    }

    void connect() {
        radio.connect();
        delay(1000);
    }
    void setBoiler(float temperature) { display.sendBoilerControl(0, BoilerControlMode::Temperature, temperature); }
};

void test_commands_arrive_with_the_right_values() {
    Link link;
    link.connect();
    std::vector<float> pump, tune, scales;
    gm::HeaterSettings heater = gaggimate_HeaterSettings_init_zero;
    gm::PumpSettings pumpModel = gaggimate_PumpSettings_init_zero;
    std::vector<int> leds;
    float pressureScale = 0;
    int relay = -1, scaleTares = 0;
    link.controller.onPumpControl([&](uint8_t index, PumpControlMode mode, float power, float pressure, float flow) {
        pump = {static_cast<float>(index), static_cast<float>(mode), power, pressure, flow};
    });
    link.controller.onRelayControl([&](uint8_t index, bool open) { relay = index * 10 + open; });
    link.controller.onHeaterSettings([&](const gm::HeaterSettings &settings) { heater = settings; });
    link.controller.onPumpSettings([&](const gm::PumpSettings &settings) { pumpModel = settings; });
    link.controller.onAutotune([&](uint32_t time, uint32_t samples, uint32_t watts) {
        tune = {static_cast<float>(time), static_cast<float>(samples), static_cast<float>(watts)};
    });
    link.controller.onPressureScale([&](float scale) { pressureScale = scale; });
    link.controller.onHardwareScaleTare([&]() { scaleTares++; });
    link.controller.onScaleFactors(
        [&](float one, float two, uint16_t rate, float idle, float active) { scales = {one, two, 1.0f * rate, idle, active}; });
    link.controller.onLedControl([&](uint8_t channel, uint8_t brightness, LedEffect, uint8_t, uint16_t) {
        leds.push_back(channel);
        leds.push_back(brightness);
    });

    link.setBoiler(93.5f);
    link.display.sendPumpControl(0, PumpControlMode::Pressure, 0, 9, 2.5f);
    link.display.sendRelayControl(1, true);
    link.display.sendHeaterSettings(1, 2, 3, 4, true, 5, 6, 7, 8);
    link.display.sendPumpSettings(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
    link.display.sendAutotune(60, 4, 1370);
    link.display.sendPressureScale(16);
    link.display.sendScaleFactors(1.5f, 2.5f, 80, 0.5f, 0.25f);
    link.display.tare();
    link.display.tareHardwareScale();
    const LedChannelCommand channels[] = {{1, 100}, {2, 200}};
    link.display.sendLedControl(channels, 2);
    delay(1000);

    TEST_ASSERT_EQUAL_FLOAT(93.5f, link.boiler);
    TEST_ASSERT_TRUE((pump == std::vector<float>{0, 1, 0, 9, 2.5f}));
    TEST_ASSERT_EQUAL(11, relay);
    const float gains[] = {heater.kp, heater.ki, heater.kd, heater.kf, heater.steam_kp, heater.steam_ki, heater.steam_kd};
    const float expected[] = {1, 2, 3, 4, 6, 7, 8};
    TEST_ASSERT_EQUAL_FLOAT_ARRAY(expected, gains, 7);
    TEST_ASSERT_TRUE(heater.heater_coordination_enabled);
    TEST_ASSERT_EQUAL(5, heater.handover_ms);
    TEST_ASSERT_EQUAL_FLOAT(4, pumpModel.d);
    TEST_ASSERT_EQUAL_FLOAT(8, pumpModel.maxBLDCPower);
    TEST_ASSERT_EQUAL_FLOAT(12, pumpModel.slipD);
    TEST_ASSERT_TRUE((tune == std::vector<float>{60, 4, 1370}));
    TEST_ASSERT_EQUAL_FLOAT(16, pressureScale);
    TEST_ASSERT_TRUE((scales == std::vector<float>{1.5f, 2.5f, 80, 0.5f, 0.25f}));
    TEST_ASSERT_EQUAL(1, link.tares);
    TEST_ASSERT_EQUAL(1, scaleTares);
    TEST_ASSERT_TRUE((leds == std::vector<int>{1, 100, 2, 200}));
    TEST_ASSERT_TRUE(link.display.isIdle());
}

void test_measurements_arrive_with_the_right_values() {
    Link link;
    std::string hardware, version;
    uint32_t protocol = 0;
    bool pressure = false, dimming = true;
    link.display.onSystemInfo(
        [&](const char *hw, const char *v, uint32_t p, bool dim, bool press, bool, bool, bool, const std::vector<uint32_t> &) {
            hardware = hw;
            version = v;
            protocol = p;
            dimming = dim;
            pressure = press;
        });
    link.connect();
    TEST_ASSERT_EQUAL_STRING("GaggiMate Pro Rev 1.1", hardware.c_str());
    TEST_ASSERT_EQUAL_STRING("v1.10.0", version.c_str());
    TEST_ASSERT_EQUAL(gm_proto::PROTOCOL_VERSION, protocol);
    TEST_ASSERT_TRUE(pressure);
    TEST_ASSERT_FALSE(dimming);

    std::vector<float> sensor, tune, weight;
    float volume = 0;
    uint32_t distance = 0;
    link.display.onSensorData([&](float t, float, float p, float puck, float pump, float resistance, float power, float heater,
                                  float) { sensor = {t, p, puck, pump, resistance, power, heater}; });
    link.display.onAutotuneResult([&](float kp, float ki, float kd, float kf) { tune = {kp, ki, kd, kf}; });
    link.display.onVolumetricMeasurement([&](float v) { volume = v; });
    link.display.onScaleMeasurement([&](float w, float one, float two, bool, bool) { weight = {w, one, two}; });
    link.display.onTofMeasurement([&](uint32_t d) { distance = d; });
    link.controller.sendSensorData(93, 9, 1, 2, 3, 4, 5);
    link.controller.sendAutotuneResult(1, 2, 3, 4);
    link.controller.sendVolumetricMeasurement(36);
    link.controller.sendScaleMeasurement(18, 10, 8, true, true);
    link.controller.sendTofMeasurement(120);
    link.controller.sendButtonState(0, true);
    delay(200);
    link.controller.sendButtonState(0, false);
    link.controller.sendError(ERROR_CODE_RUNAWAY);
    delay(1000);
    TEST_ASSERT_TRUE((sensor == std::vector<float>{93, 9, 1, 2, 3, 4, 5}));
    TEST_ASSERT_TRUE((tune == std::vector<float>{1, 2, 3, 4}));
    TEST_ASSERT_EQUAL_FLOAT(36, volume);
    TEST_ASSERT_TRUE((weight == std::vector<float>{18, 10, 8}));
    TEST_ASSERT_EQUAL(120, distance);
    TEST_ASSERT_TRUE((link.buttons == std::vector<bool>{true, false}));
    TEST_ASSERT_TRUE((link.errors == std::vector<int>{ERROR_CODE_RUNAWAY}));
}

void test_lost_command_is_sent_again() {
    Link link;
    link.connect();
    int toLose = 3;
    link.radio.loses = [&](To to) { return to == To::CONTROLLER && toLose-- > 0; };
    link.setBoiler(93);
    delay(500);
    TEST_ASSERT_EQUAL_FLOAT(-1, link.boiler);
    delay(1500);
    TEST_ASSERT_EQUAL(1, link.boilers.size());
    TEST_ASSERT_EQUAL_FLOAT(93, link.boiler);
    TEST_ASSERT_EQUAL(0, link.sendFailures);
}

// The controller did get it, but the display doesn't know and repeats it.
void test_command_runs_once_when_only_the_answer_is_lost() {
    Link link;
    link.connect();
    int toLose = 3;
    link.radio.loses = [&](To to) { return to == To::DISPLAY_ && toLose-- > 0; };
    link.display.tare();
    delay(3000);
    TEST_ASSERT_EQUAL(1, link.tares);
    TEST_ASSERT_EQUAL(3, link.display.getRetransmits());
    TEST_ASSERT_TRUE(link.display.isIdle());
}

// Opens and closes the valve on a radio that loses a third of all messages. Like the real display, this one sends the state
// again when it hears that a message never arrived.
void test_bad_radio_never_ends_in_the_wrong_state() {
    int sendFailures = 0;
    for (int seed = 1; seed <= 20; seed++) {
        Link link;
        link.connect();
        std::mt19937 random(seed);
        link.radio.loses = [&](To) { return random() % 3 == 0; };
        int handledFailures = 0;
        for (int step = 1; step <= 250; step++) {
            const int command = std::min(step, 100); // 100 = valve closed, and then only waiting
            if (step <= 100 || link.sendFailures > handledFailures) {
                handledFailures = link.sendFailures;
                const gm::Payload batch[] = {link.display.buildRelayControl(0, command % 2 != 0),
                                             link.display.buildBoilerControl(0, BoilerControlMode::Temperature, command)};
                link.display.sendBatch(batch, 2);
            }
            delay(random() % 400);
        }
        TEST_ASSERT_EQUAL_FLOAT(100, link.boiler);
        TEST_ASSERT_FALSE(link.valve);
        for (size_t i = 1; i < link.boilers.size(); i++) // an old command never comes after a newer one
            TEST_ASSERT_GREATER_OR_EQUAL_FLOAT(link.boilers[i - 1], link.boilers[i]);
        for (size_t i = 0; i < link.valves.size(); i++)
            TEST_ASSERT_EQUAL(static_cast<int>(link.boilers[i]) % 2 != 0, link.valves[i]);
        sendFailures += link.sendFailures;
        board::reset();
    }
    TEST_ASSERT_GREATER_THAN(0, sendFailures); // bad enough to test that too
}

// The display gives up on a message after a while. It must say so, because then it sends the whole state again.
void test_display_hears_that_a_command_never_arrived() {
    Link link;
    link.connect();
    link.radio.loses = [](To) { return true; };
    link.display.sendRelayControl(0, false);
    delay(5000);
    TEST_ASSERT_EQUAL(0, link.sendFailures);
    delay(5000);
    TEST_ASSERT_EQUAL(1, link.sendFailures);
    TEST_ASSERT_EQUAL(0, link.valves.size());

    link.radio.loses = [](To) { return false; };
    link.display.sendRelayControl(0, false);
    delay(200);
    TEST_ASSERT_EQUAL(1, link.valves.size());
}

// Both sides stop the shot when they hear this.
void test_both_sides_hear_that_the_connection_is_lost() {
    Link link;
    bool display = false, controller = false;
    link.display.onConnectionChanged([&](bool connected) { display = connected; });
    link.controller.onConnectionChange([&](bool connected) { controller = connected; });
    for (int i = 0; i < 3; i++) {
        link.connect();
        TEST_ASSERT_TRUE(display && controller);
        TEST_ASSERT_TRUE(link.display.isConnected() && link.controller.isConnected());
        link.radio.disconnect();
        delay(100);
        TEST_ASSERT_FALSE(display || controller);
        TEST_ASSERT_FALSE(link.display.isConnected() || link.controller.isConnected());
    }
}

void test_old_command_does_not_run_after_a_reconnect() {
    Link link;
    link.connect();
    link.radio.loses = [](To) { return true; };
    link.display.sendRelayControl(0, true); // under way
    link.setBoiler(140);                    // waits its turn
    delay(100);
    link.radio.disconnect();
    link.display.sendRelayControl(0, true); // nobody listens
    link.radio.loses = [](To) { return false; };
    delay(2000);
    link.connect();
    link.display.sendPing();
    delay(3000);
    TEST_ASSERT_EQUAL(1, link.pings);
    TEST_ASSERT_EQUAL(0, link.valves.size());
    TEST_ASSERT_EQUAL(0, link.boilers.size());
}

void test_every_new_connection_works() {
    Link link;
    for (int i = 1; i <= 5; i++) {
        link.connect();
        const int infos = link.infos;
        link.display.sendPing();
        for (int n = 0; n < i; n++) { // another number of messages each time
            link.setBoiler(i * 10 + n);
            delay(200);
        }
        TEST_ASSERT_EQUAL(i, link.pings);
        TEST_ASSERT_EQUAL_FLOAT(i * 10 + i - 1, link.boiler);
        TEST_ASSERT_EQUAL(i * (i + 1) / 2, link.boilers.size());
        TEST_ASSERT_GREATER_THAN(infos, link.infos); // the first ping asks for it again
        link.radio.disconnect();
        delay(500);
    }
}

// While one message is under way, the others wait: only the newest value of each counts, and the ping goes first.
void test_waiting_commands_are_replaced_by_newer_ones() {
    Link link;
    link.connect();
    std::vector<char> order;
    link.controller.onPing([&]() { order.push_back('p'); });
    link.controller.onBoilerControl([&](uint8_t, BoilerControlMode, float setpoint) {
        order.push_back('b');
        link.boilers.push_back(setpoint);
    });
    link.controller.onTare([&]() { order.push_back('t'); });
    link.radio.loses = [](To) { return true; };
    link.setBoiler(90);
    delay(20);
    link.display.tare();
    link.setBoiler(91);
    link.setBoiler(92);
    link.display.sendPing();
    link.radio.loses = [](To) { return false; };
    delay(2000);
    TEST_ASSERT_TRUE((link.boilers == std::vector<float>{90, 92}));
    TEST_ASSERT_EQUAL_STRING("bpbt", std::string(order.begin(), order.end()).c_str());
}

void test_measurements_are_not_repeated() {
    Link link;
    link.connect();
    delay(3000);
    const int toDisplay = link.radio.sentToDisplay, toController = link.radio.sentToController;
    link.radio.loses = [](To) { return true; };
    link.controller.sendSensorData(90, 0, 0, 0, 0);
    delay(1000);
    link.radio.loses = [](To) { return false; };
    TEST_ASSERT_EQUAL_FLOAT(-1, link.temperature);
    link.controller.sendSensorData(91, 0, 0, 0, 0);
    delay(1000);
    TEST_ASSERT_EQUAL_FLOAT(91, link.temperature);
    TEST_ASSERT_EQUAL(toDisplay + 2, link.radio.sentToDisplay);
    TEST_ASSERT_EQUAL(toController, link.radio.sentToController); // and not confirmed either
}

void test_nothing_gets_lost_when_the_controller_is_busy() {
    Link link;
    link.connect();
    link.controller.onBoilerControl([&](uint8_t, BoilerControlMode, float setpoint) {
        link.boilers.push_back(setpoint);
        delay(200);
    });
    for (int i = 1; i <= 30; i++) {
        link.setBoiler(i);
        delay(60); // time to be sent, so none replaces another
    }
    delay(20000);
    TEST_ASSERT_EQUAL_FLOAT(30, link.boilers.back());
    for (size_t i = 1; i < link.boilers.size(); i++)
        TEST_ASSERT_GREATER_THAN_FLOAT(link.boilers[i - 1], link.boilers[i]);
    TEST_ASSERT_EQUAL(0, link.sendFailures);
}

// More than fits in one Bluetooth message.
void test_large_batch_is_split() {
    Link link;
    link.connect();
    LedChannelCommand channels[10];
    for (uint8_t i = 0; i < 10; i++)
        channels[i] = {i, 255, LedEffect::Off, 200, 10000};
    int leds = 0, pumpModels = 0, heaters = 0, factors = 0;
    link.controller.onLedControl([&](uint8_t, uint8_t, LedEffect, uint8_t, uint16_t) { leds++; });
    link.controller.onPumpSettings([&](const gm::PumpSettings &) { pumpModels++; });
    link.controller.onHeaterSettings([&](const gm::HeaterSettings &) { heaters++; });
    link.controller.onScaleFactors([&](float, float, uint16_t, float, float) { factors++; });
    const gm::Payload batch[] = {
        link.display.buildLedControl(channels, 10),
        link.display.buildPumpSettings(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12),
        link.display.buildHeaterSettings(1, 2, 3, 4, true, 5, 6, 7, 8),
        link.display.buildScaleFactors(1, 2),
        link.display.buildRelayControl(0, true),
        link.display.buildBoilerControl(0, BoilerControlMode::Temperature, 93),
    };
    const int before = link.radio.sentToController;
    link.display.sendBatch(batch, 6);
    delay(1000);
    TEST_ASSERT_GREATER_THAN(before + 1, link.radio.sentToController);
    TEST_ASSERT_EQUAL(10, leds);
    TEST_ASSERT_EQUAL(1, pumpModels);
    TEST_ASSERT_EQUAL(1, heaters);
    TEST_ASSERT_EQUAL(1, factors);
    TEST_ASSERT_TRUE(link.valve);
    TEST_ASSERT_EQUAL_FLOAT(93, link.boiler);
}

// On a slow link an answer takes longer than the first waiting time. Repeating everything would make it slower still.
void test_slow_radio_is_not_flooded() {
    Link link;
    link.radio.delayMs = 200;
    link.connect();
    delay(5000);
    for (int i = 0; i < 20; i++) {
        link.setBoiler(i);
        delay(1000);
    }
    TEST_ASSERT_LESS_THAN(5, link.display.getRetransmits());
    TEST_ASSERT_EQUAL(20, link.boilers.size());
    TEST_ASSERT_FLOAT_WITHIN(20, 400, link.display.getLatencyMs());
}

void test_garbage_is_ignored() {
    Link link;
    link.connect();
    std::mt19937 random(1);
    for (int i = 0; i < 1000; i++) {
        std::vector<uint8_t> bytes(1 + random() % 244, 0xFF); // no valid message starts like this
        for (size_t n = 10; n < bytes.size(); n++)
            bytes[n] = random();
        link.radio.controller->emitData(bytes.data(), bytes.size());
        link.radio.display->emitData(bytes.data(), bytes.size());
    }
    TEST_ASSERT_EQUAL(0, link.boilers.size() + link.valves.size() + link.errors.size());
    link.setBoiler(93);
    delay(200);
    TEST_ASSERT_EQUAL_FLOAT(93, link.boiler);
}

void setUp() { board::reset(); }
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_commands_arrive_with_the_right_values);
    RUN_TEST(test_measurements_arrive_with_the_right_values);
    RUN_TEST(test_lost_command_is_sent_again);
    RUN_TEST(test_command_runs_once_when_only_the_answer_is_lost);
    RUN_TEST(test_bad_radio_never_ends_in_the_wrong_state);
    RUN_TEST(test_display_hears_that_a_command_never_arrived);
    RUN_TEST(test_both_sides_hear_that_the_connection_is_lost);
    RUN_TEST(test_old_command_does_not_run_after_a_reconnect);
    RUN_TEST(test_every_new_connection_works);
    RUN_TEST(test_waiting_commands_are_replaced_by_newer_ones);
    RUN_TEST(test_measurements_are_not_repeated);
    RUN_TEST(test_nothing_gets_lost_when_the_controller_is_busy);
    RUN_TEST(test_large_batch_is_split);
    RUN_TEST(test_slow_radio_is_not_flooded);
    RUN_TEST(test_garbage_is_ignored);
    return UNITY_END();
}
