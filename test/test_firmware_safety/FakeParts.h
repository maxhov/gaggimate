// Stand-ins for the parts around the safety code. They claim the include guards of the real headers, so the real
// GaggiMateController.cpp binds to these. The controller, heater, coordinator, thermocouple code and relays are real.
#pragma once

#include <Arduino.h>
#include <GaggiMateComm.h>
#include <MachineHardwareSettings.h>
#include <freertos/queue.h>
#include <peripherals/NtcTiming.h>
#include <peripherals/PressureTiming.h>
#include <peripherals/Pump.h>
#include <peripherals/TemperatureSensor.h>

// The link to the display: a test calls the on... callbacks like the display would and reads what was sent.
#define GAGGIMATE_SERVER_H
class GaggiMateServer {
  public:
    inline static GaggiMateServer *instance = nullptr;
    GaggiMateServer() { instance = this; }

    bool connected = true;
    bool updating = false;
    int disconnects = 0;
    std::vector<int> errors;
    std::vector<std::array<float, 4>> autotuneResults;
    gm::Payload lastSensorData = gaggimate_Payload_init_zero;

    std::function<void()> ping, updateStart, tare, scaleTare;
    std::function<void(uint8_t, BoilerControlMode, float)> boiler;
    std::function<void(uint8_t, PumpControlMode, float, float, float)> pump;
    std::function<void(uint8_t, bool)> relay;
    std::function<void(const gm::HeaterSettings &)> heaterSettings;
    std::function<void(gm::PumpSettings)> pumpSettings;
    std::function<void(uint32_t, uint32_t, uint32_t)> autotune;
    std::function<void(const gm::MachineHardwareSettings &)> machineHardware;
    std::function<void(float)> pressureScale;
    std::function<void(float, float, uint16_t, float, float)> scaleFactors;
    std::function<void(uint8_t, uint8_t, LedEffect, uint8_t, uint16_t)> led;
    std::function<void(bool)> connection;

    void enableUart(uint8_t, uint8_t) {}
    void init(const String &, const String &, const String &, const gm::DeviceCapabilities &, bool) {}
    bool isConnected() const { return connected; }
    bool isUartUpdating() const { return updating; }
    bool isUpdating() const { return updating; }
    void disconnect() { disconnects++; }
    void sendError(int code) { errors.push_back(code); }
    void sendAutotuneResult(float kp, float ki, float kd, float kf) { autotuneResults.push_back({kp, ki, kd, kf}); }
    void sendButtonState(uint8_t, bool) {}
    void sendTofMeasurement(uint32_t) {}
    void sendScaleMeasurement(float, float, float, bool, bool) {}
    void sendMachineHardwareStatus(uint32_t, bool, bool) {}
    void sendUnreliableBatch(const gm::Payload *payloads, size_t count) { lastSensorData = payloads[count - 1]; }
    gm::Payload buildVolumetricMeasurement(float) { return gaggimate_Payload_init_zero; }

    template <class T> void onPing(T cb) { ping = cb; }
    template <class T> void onUpdateStart(T cb) { updateStart = cb; }
    template <class T> void onTare(T cb) { tare = cb; }
    template <class T> void onHardwareScaleTare(T cb) { scaleTare = cb; }
    template <class T> void onBoilerControl(T cb) { boiler = cb; }
    template <class T> void onPumpControl(T cb) { pump = cb; }
    template <class T> void onRelayControl(T cb) { relay = cb; }
    template <class T> void onHeaterSettings(T cb) { heaterSettings = cb; }
    template <class T> void onPumpSettings(T cb) { pumpSettings = cb; }
    template <class T> void onAutotune(T cb) { autotune = cb; }
    template <class T> void onMachineHardware(T cb) { machineHardware = cb; }
    template <class T> void onPressureScale(T cb) { pressureScale = cb; }
    template <class T> void onScaleFactors(T cb) { scaleFactors = cb; }
    template <class T> void onLedControl(T cb) { led = cb; }
    template <class T> void onConnectionChange(T cb) { connection = cb; }
};

class TwoWire {
  public:
    bool begin(int, int, uint32_t) { return true; }
    void beginTransmission(uint8_t) {}
    uint8_t endTransmission() { return 2; } // no addon answers
};
inline TwoWire Wire, Wire1;

class SoftWire {
  public:
    SoftWire(uint8_t, uint8_t) {}
    void setTxBuffer(void *, size_t) {}
    void setRxBuffer(void *, size_t) {}
    void setTimeout_ms(uint16_t) {}
    void setDelay_us(uint8_t) {}
    void begin() {}
};

#define SOFTWIREBUS_H
class SoftWireBus {
  public:
    explicit SoftWireBus(SoftWire *) {}
};

#define LEDCONTROLLER_H
class LedController {
  public:
    explicit LedController(SoftWireBus *) {}
    void setup() {}
    bool isAvailable() { return false; }
    void setChannel(uint8_t, uint8_t) {}
    void healthCheck() {}
};

#define DISTANCESENSOR_H
class DistanceSensor {
  public:
    DistanceSensor(SoftWireBus *, std::function<void(int)>) {}
    void setup() {}
};

#define ADS_ADC_H
constexpr uint32_t ADC_I2C_CLOCK_HZ = 400000;
typedef void *SemaphoreHandle_t;
class ADSAdc {
  public:
    template <class... T> explicit ADSAdc(T...) {}
    void setup() {}
};

#define PRESSURESENSOR_H
class PressureSensor {
  public:
    PressureSensor(ADSAdc *, PressureControlRate) {}
    void setup() {}
    float getPressure() const { return 0.0f; }
    void setScale(float) {}
};

#define NTCTHERMOCOUPLE_H
class NtcThermistor : public TemperatureSensor {
  public:
    template <class... T> explicit NtcThermistor(T...) {}
    float read() override { return 0.0f; }
    bool isErrorState() override { return true; }
    void setup() override {}
};

#define HARDWARESCALE_H
class HardwareScale {
  public:
    template <class... T> explicit HardwareScale(T...) {}
    void setup() {}
    bool isAvailable() const { return false; }
    void setBrewingActive(bool) {}
    void tare() {}
    void setConfiguration(float, float, uint16_t, float, float) {}
};

#define GEARPUMPADDON_H
class GearpumpAddon {
  public:
    GearpumpAddon(uint8_t, uint8_t, uint8_t, uint8_t, TwoWire &, bool) {}
    void setup(float *) {}
    SemaphoreHandle_t sharedBusMutex() const { return nullptr; }
    void setMaxPower(float) {}
};

#define DIMMEDPUMP_H
class DimmedPump : public Pump {
  public:
    inline static DimmedPump *instance = nullptr;
    DimmedPump(uint8_t, uint8_t, PressureSensor *, PressureControlRate) { instance = this; }

    float power = 0.0f;
    float pressureTarget = 0.0f;
    float flowTarget = 0.0f;
    float flow = 0.0f;
    int valve = 0;

    void setup() override {}
    void loop() override {}
    void setPower(float setpoint) override {
        power = setpoint;
        pressureTarget = flowTarget = 0.0f;
    }
    bool isRunning() const { return power > 0.0f || pressureTarget > 0.0f || flowTarget > 0.0f; }
    float *getPumpPowerPtr() override { return &power; }
    float *getPumpFlowPtr() { return &flow; }
    int *getValveStatusPtr() { return &valve; }
    void setPressureTarget(float pressure, float) { pressureTarget = pressure; }
    void setFlowTarget(float target, float) { flowTarget = target; }
    void setValveState(bool open) { valve = open; }
    float getPressureTarget() { return pressureTarget; }
    float getFlowTarget() { return flowTarget; }
    float getCoffeeVolume() { return 0.0f; }
    float getPumpFlow() { return flow; }
    float getPuckFlow() { return 0.0f; }
    float getPuckResistance() { return 0.0f; }
    float getPumpedWater() { return 0.0f; }
    void tare() {}
    void setPumpFlowCoeff(float, float) {}
    void setPumpFlowPolyCoeffs(float, float, float, float) {}
    void setPumpSlipPolyCoeffs(float, float, float, float) {}
    void setGains(float, float, float) {}
    void setBinaryMode(bool) {}
};
