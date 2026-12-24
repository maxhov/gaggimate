// A Bluetooth scale is used from one task only. Another task that uses it can crash the display: the main loop may remove
// the scale at that moment, and a task that gets other notifications does not wait for the answer of the scale.

#include <unity.h>

#include "FakeBoard.h"
#include <display/core/PluginManager.cpp>
#include <display/core/constants.h>
#include <remote_scales.h>
#include <utility>

#define xTaskGetCurrentTaskHandle() static_cast<TaskHandle_t>(board::current)

#define CONTROLLER_H
enum class VolumetricMeasurementSource { INACTIVE, FLOW_ESTIMATION, BLUETOOTH, HARDWARE };
struct Settings {
    String savedScale = "aa:bb", savedScaleName;
    String getSavedScale() const { return savedScale; }
    void setSavedScale(const String &value) { savedScale = value; }
    String getSavedScaleName() const { return savedScaleName; }
    void setSavedScaleName(const String &value) { savedScaleName = value; }
};
class Controller {
  public:
    Settings settings;
    Settings &getSettings() { return settings; }
    int getMode() const { return MODE_BREW; }
    void onVolumetricMeasurement(double, VolumetricMeasurementSource) {}
};

#include <display/plugins/BLEScalePlugin.cpp>

static board::Task *loopTask;
static bool inRange, usedByOtherTask, usedAfterRemoval;
static uint32_t connectMs;
static std::vector<std::string> commands;
static int scalesAlive;

class FakeScale : public RemoteScales {
  public:
    FakeScale() { scalesAlive++; }
    ~FakeScale() override { scalesAlive--; }
    bool isConnected() override { return use() && connected && inRange; }
    bool connect() override {
        connected = use();
        delay(connectMs);
        return true;
    }
    void disconnect() override { connected = !use(); }
    void update() override { use(); }
    bool tare() override { return send("tare"); }
    void stopTimer() override { send("stop"); }
    void shutdown() override { use(); }
    std::string getDeviceName() const override { return use() ? "Fake" : ""; }
    std::string getDeviceAddress() const override { return use() ? "aa:bb" : ""; }
    int getRSSI() const override { return use() ? -50 : 0; }
    uint8_t getBatteryLevel() const override { return use() ? 80 : 0; }
    bool hasBatteryLevel() const override { return use(); }

  private:
    bool connected = false;

    static bool use() {
        usedByOtherTask |= board::current != loopTask;
        return true;
    }
    static bool send(const char *command) {
        use();
        delay(30); // the answer of the scale
        usedAfterRemoval |= scalesAlive == 0;
        commands.push_back(command);
        return true;
    }
};

std::unique_ptr<RemoteScales> RemoteScalesFactory::create(const DiscoveredDevice &) { return std::make_unique<FakeScale>(); }

static Controller *controller;
static PluginManager *plugins;

static std::function<void()> onLoop; // runs once on the main loop

void setUp() {
    BLEScales.~BLEScalePlugin();
    new (&BLEScales) BLEScalePlugin();
    board::reset();
    delete plugins;
    delete controller;
    plugins = new PluginManager();
    controller = new Controller();
    connectMs = 100;
    inRange = true;
    BLEScales.setup(controller, plugins);
    loopTask = board::startTask([]() {
        while (true) {
            BLEScales.loop();
            if (onLoop)
                std::exchange(onLoop, nullptr)();
            delay(5);
        }
    });
    plugins->trigger("controller:bluetooth:connect");
    delay(5000);
    usedByOtherTask = usedAfterRemoval = false;
    commands.clear();
}

void tearDown() {}

static void onOtherTask(std::function<void()> run) {
    board::startTask([run]() {
        run();
        while (true)
            delay(1000000);
    });
}

static void assertCommands(std::vector<std::string> expected) {
    TEST_ASSERT_EQUAL(expected.size(), commands.size());
    for (size_t i = 0; i < expected.size(); i++)
        TEST_ASSERT_EQUAL_STRING(expected[i].c_str(), commands[i].c_str());
}

void test_brew_from_the_web_page_waits_for_the_tare() {
    size_t tared = 0;
    onOtherTask([&tared]() {
        plugins->trigger("controller:brew:prestart");
        tared = commands.size();
    });
    delay(1000);
    assertCommands({"tare", "tare"});
    TEST_ASSERT_EQUAL(2, tared);
    TEST_ASSERT_FALSE(usedByOtherTask);
}

void test_brew_from_the_main_loop_is_tared_at_once() {
    size_t sent = 0;
    onLoop = [&sent]() {
        plugins->trigger("controller:brew:end"); // of the shot before
        plugins->trigger("controller:brew:prestart");
        sent = commands.size();
    };
    delay(1000);
    assertCommands({"stop", "tare", "tare"});
    TEST_ASSERT_EQUAL(3, sent);
}

void test_scale_lost_at_the_end_of_a_brew() {
    for (int offset = 0; offset < 1000; offset += 5) { // the main loop checks the scale once per second
        inRange = true;
        delay(3000 + offset);
        onOtherTask([]() { plugins->trigger("controller:brew:end"); });
        delay(1);
        inRange = false;
        delay(2000);
        board::tasks.resize(1);
    }
    TEST_ASSERT_FALSE(usedAfterRemoval);
    TEST_ASSERT_FALSE(usedByOtherTask);
}

void test_timer_of_the_last_brew_stops_before_the_next_tare() {
    onOtherTask([]() {
        plugins->trigger("controller:brew:end");
        plugins->trigger("controller:brew:prestart");
    });
    delay(1000);
    assertCommands({"stop", "tare", "tare"});
}

void test_no_tare_in_the_middle_of_a_shot() {
    onLoop = []() { delay(5000); }; // the main loop hangs
    delay(10);
    unsigned long waited = 0;
    onOtherTask([&waited]() {
        const unsigned long start = millis();
        plugins->trigger("controller:brew:prestart");
        waited = millis() - start;
    });
    delay(10000);
    assertCommands({});
    TEST_ASSERT_UINT32_WITHIN(50, 750, waited);
}

void test_other_tasks_read_the_state_of_the_scale() {
    onOtherTask([]() {
        TEST_ASSERT_TRUE(BLEScales.isConnected());
        TEST_ASSERT_EQUAL_STRING("Fake", BLEScales.getName().c_str());
        TEST_ASSERT_EQUAL_STRING("aa:bb", BLEScales.getUUID().c_str());
        TEST_ASSERT_EQUAL(-50, BLEScales.getRSSI());
        TEST_ASSERT_TRUE(BLEScales.hasBatteryLevel());
        TEST_ASSERT_EQUAL(80, BLEScales.getBatteryLevel());
    });
    delay(100);
    TEST_ASSERT_FALSE(usedByOtherTask);
    inRange = false;
    delay(100);
    TEST_ASSERT_FALSE(BLEScales.isConnected());
    TEST_ASSERT_EQUAL_STRING("", BLEScales.getName().c_str());
    TEST_ASSERT_FALSE(BLEScales.hasBatteryLevel());
}

void test_another_scale_can_be_chosen_after_forgetting() {
    onOtherTask([]() { BLEScales.forget(); });
    delay(2000);
    TEST_ASSERT_FALSE(BLEScales.isConnected());
    TEST_ASSERT_EQUAL_STRING("", controller->settings.savedScale.c_str());
    onOtherTask([]() { BLEScales.connect("aa:bb"); });
    delay(2000);
    TEST_ASSERT_TRUE(BLEScales.isConnected());
    TEST_ASSERT_EQUAL_STRING("Fake", controller->settings.savedScaleName.c_str());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_brew_from_the_web_page_waits_for_the_tare);
    RUN_TEST(test_brew_from_the_main_loop_is_tared_at_once);
    RUN_TEST(test_scale_lost_at_the_end_of_a_brew);
    RUN_TEST(test_timer_of_the_last_brew_stops_before_the_next_tare);
    RUN_TEST(test_no_tare_in_the_middle_of_a_shot);
    RUN_TEST(test_other_tasks_read_the_state_of_the_scale);
    RUN_TEST(test_another_scale_can_be_chosen_after_forgetting);
    const int failures = UNITY_END();
    fflush(stdout);
    _Exit(failures); // the scale plugin's destructor waits, and there is no fake time left by then
}
