#ifndef BLESCALEPLUGIN_H
#define BLESCALEPLUGIN_H
#include "../core/Plugin.h"
#include "remote_scales.h"
#include "remote_scales_plugin_registry.h"
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <memory>
#include <mutex>
#include <optional>

void on_ble_measurement(float value);

constexpr unsigned long UPDATE_INTERVAL_MS = 1000;
// Listening window after a scan request before scale:scan:complete; the lib's scan itself is continuous.
constexpr unsigned long SCAN_WINDOW_MS = 5000;
// Restart period of the continuous scale scan; NimBLE keeps advertisers whose scan response never arrived until the scan ends.
constexpr unsigned long SCAN_REFRESH_MS = 60000;

class BLEScalePlugin : public Plugin {
  public:
    BLEScalePlugin();
    ~BLEScalePlugin();

    void setup(Controller *controller, PluginManager *pluginManager) override;
    void loop() override;

    void connect(const std::string &uuid);
    void scan();
    void forget();
    void disconnect();
    void onMeasurement(float value);
    bool isConnected() const { return read(&ScaleInfo::connected); }
    std::string getName() const { return read(&ScaleInfo::name); }
    std::string getUUID() const { return read(&ScaleInfo::uuid); }
    int getRSSI() const { return read(&ScaleInfo::rssi); }
    bool hasBatteryLevel() const { return read(&ScaleInfo::hasBattery); }
    uint8_t getBatteryLevel() const { return read(&ScaleInfo::battery); }

    std::vector<DiscoveredDevice> getDiscoveredScales() const;
    // Tares on the main loop. Other tasks wait for it, but no longer than TARE_WAIT_MS.
    void tare();

  private:
    void update();
    void sendTare(std::optional<unsigned long> requestedAt = std::nullopt);
    void sendRequestedStop();
    void updateInfo();
    void pollScaleMetadata();

    void maintainScan(unsigned long now);
    void establishConnection();
    void emitScanComplete();
    void emitConnectError(const std::string &address, const char *reason);

    // Only the main loop sends to `scale`, reads its state and removes it. Other tasks leave a request, and read this copy
    // of its state. (Weights arrive on the Bluetooth task, which is done with the scale once it is disconnected.) Besides,
    // NimBLE 1.4 waits for the answer of a scale with ulTaskNotifyTake(), which any other notification ends early, and the
    // answer then lands in a dead stack frame. The web server's task gets such notifications all the time, the main loop
    // does not.
    struct ScaleInfo {
        bool connected = false;
        std::string name;
        std::string uuid;
        int rssi = 0;
        bool hasBattery = false;
        uint8_t battery = REMOTE_SCALES_BATTERY_UNKNOWN;
    };
    template <typename T> T read(T ScaleInfo::*field) const {
        std::lock_guard<std::mutex> lock(mutex);
        return info.*field;
    }
    mutable std::mutex mutex; // guards info and uuid
    ScaleInfo info;

    static constexpr unsigned long TARE_WAIT_MS = 750;
    std::atomic<TaskHandle_t> loopTask{nullptr};
    std::atomic<uint32_t> taresRequested{0};
    std::atomic<uint32_t> taresHandled{0};
    std::atomic<unsigned long> tareRequestedAt{0};
    std::atomic<bool> stopTimerRequested{false};

    std::atomic<bool> active{false};
    std::atomic<bool> shutdownPending{false}; // set on entering standby, consumed by loop() before disconnecting
    std::atomic<bool> doConnect{false};
    std::string uuid;

    std::atomic<bool> scanRequested{false};   // set by scan() from any task, consumed in loop()
    std::atomic<bool> forgetRequested{false}; // set by forget() from any task, consumed in loop()
    bool scanWindowOpen = false;
    unsigned long scanDeadline = 0;
    unsigned long scanRunningSince = 0; // 0 = scanner not running

    unsigned long lastUpdate = 0;

    // Cached scale-metadata values used to avoid firing an event for each
    // unchanged poll tick. Reset when the scale disconnects.
    uint8_t lastBatteryLevel = REMOTE_SCALES_BATTERY_UNKNOWN;
    ScaleWeightUnit lastWeightUnit = ScaleWeightUnit::UNKNOWN;

    // Rate limiting for callbacks
    unsigned long lastMeasurementTime = 0;
    static constexpr unsigned long MIN_MEASUREMENT_INTERVAL_MS = 10; // Max 100 measurements per second

    Controller *controller = nullptr;
    PluginManager *pluginManager = nullptr;
    RemoteScalesPluginRegistry *pluginRegistry = nullptr;
    std::unique_ptr<RemoteScalesScanner> scanner;
    std::unique_ptr<RemoteScales> scale = nullptr;
};

extern BLEScalePlugin BLEScales;

#endif // BLESCALEPLUGIN_H
