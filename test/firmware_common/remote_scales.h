// The Bluetooth scale library with one fake scale (see FakeScale in test_firmware_scale).
#pragma once

#include <Arduino.h>
#include <memory>
#include <string>
#include <vector>

constexpr uint8_t REMOTE_SCALES_BATTERY_UNKNOWN = 255;
enum class ScaleWeightUnit { UNKNOWN, GRAMS, OUNCES };

struct ScaleAddress {
    std::string address;
    std::string toString() const { return address; }
};

class DiscoveredDevice {
  public:
    ScaleAddress getAddress() const { return {"aa:bb"}; }
    std::string getName() const { return "Fake"; }
    int getRSSI() const { return -50; }
};

class RemoteScales {
  public:
    virtual ~RemoteScales() = default;
    virtual bool isConnected() = 0;
    virtual bool connect() = 0;
    virtual void disconnect() = 0;
    virtual void update() = 0;
    virtual bool tare() = 0;
    virtual void stopTimer() = 0;
    virtual void shutdown() = 0;
    virtual std::string getDeviceName() const = 0;
    virtual std::string getDeviceAddress() const = 0;
    virtual int getRSSI() const = 0;
    virtual uint8_t getBatteryLevel() const = 0;
    virtual bool hasBatteryLevel() const = 0;
    bool hasTimerControl() const { return true; }
    bool hasFlowRate() const { return false; }
    float getFlowRate() const { return 0; }
    bool hasWeightUnit() const { return false; }
    ScaleWeightUnit getWeightUnit() const { return ScaleWeightUnit::UNKNOWN; }
    bool hasScaleTimer() const { return false; }
    uint32_t getScaleTimerMs() const { return 0; }
    void setLogCallback(void (*)(std::string)) {}
    void setWeightUpdatedCallback(void (*)(float)) {}
};

class RemoteScalesScanner {
  public:
    std::vector<DiscoveredDevice> getDiscoveredScales() const { return {DiscoveredDevice()}; }
    void initializeAsyncScan() { running = true; }
    void stopAsyncScan() { running = false; }
    void restartAsyncScan() { running = true; }
    bool isScanRunning() const { return running; }

  private:
    bool running = false;
};

struct NimBLEScan {
    bool isScanning() const { return true; }
};
struct NimBLEDevice {
    static NimBLEScan *getScan() {
        static NimBLEScan scan;
        return &scan;
    }
};

class RemoteScalesFactory {
  public:
    static RemoteScalesFactory *getInstance() {
        static RemoteScalesFactory factory;
        return &factory;
    }
    std::unique_ptr<RemoteScales> create(const DiscoveredDevice &); // in the test
};

struct RemoteScalesPluginRegistry {
    static RemoteScalesPluginRegistry *getInstance() { return nullptr; }
};

struct NoDriver {
    static void apply() {}
};
using AcaiaScalesPlugin = NoDriver;
using BookooScalesPlugin = NoDriver;
using DecentScalesPlugin = NoDriver;
using DifluidScalesPlugin = NoDriver;
using EclairScalesPlugin = NoDriver;
using EurekaScalesPlugin = NoDriver;
using FelicitaScalePlugin = NoDriver;
using TimemoreScalesPlugin = NoDriver;
using VariaScalesPlugin = NoDriver;
using WeighMyBrewScalePlugin = NoDriver;
using myscalePlugin = NoDriver;
using TimemoreDotScalesPlugin = NoDriver;

inline bool xPortInIsrContext() { return false; }
