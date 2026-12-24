// Bluetooth between the display and the controller, which a test can make slow or bad. Claims the include guards of the
// real Bluetooth and cable classes; everything above them is the real code of both sides.
#pragma once

#include <Arduino.h>
#include <Transport.h>
#include <deque>

class BleClientTransport;
class BleServerTransport;

enum class To { CONTROLLER, DISPLAY_ };

struct Radio {
    struct Message {
        To to;
        uint64_t arrivesUs;
        std::vector<uint8_t> bytes;
    };

    inline static Radio *instance = nullptr;
    BleClientTransport *display = nullptr;
    BleServerTransport *controller = nullptr;
    bool connected = false;
    bool displayListens = false; // only after it subscribed, a moment after the controller sees the connection
    uint32_t delayMs = 20;
    std::function<bool(To)> loses = [](To) { return false; };
    int sentToController = 0;
    int sentToDisplay = 0;
    std::deque<Message> underway;

    Radio() { instance = this; }
    void start() {
        board::every(1, [this]() { deliver(); });
    }
    bool send(To to, const uint8_t *data, size_t length) {
        if (!connected)
            return false;
        (to == To::CONTROLLER ? sentToController : sentToDisplay)++;
        if (!loses(to) && (to == To::CONTROLLER || displayListens))
            underway.push_back({to, board::nowUs + delayMs * 1000, {data, data + length}});
        return true;
    }
    void deliver();
    void connect();
    void disconnect();
};

struct FakeLink : Transport {
    size_t maxDatagram() const override { return 244; } // BLE_MAX_DATAGRAM
    bool isConnected() const override { return Radio::instance->connected; }
    using Transport::emitConnection;
    using Transport::emitData;
    void init(const String &, bool = false) {}
    void disconnect() { Radio::instance->disconnect(); }
    void clearBonds() {}
};

#define NANOPBCOMM_BLE_CLIENT_TRANSPORT_H
struct NimBLEClient {
    bool isConnected() const { return true; }
    int getRssi() const { return -50; }
};
class BleClientTransport : public FakeLink {
  public:
    BleClientTransport() { Radio::instance->display = this; }
    bool send(const uint8_t *data, size_t length) override { return Radio::instance->send(To::CONTROLLER, data, length); }
    void maintain() {}
    bool isReadyForConnection() const { return false; }
    bool connectToServer() { return false; }
    void setSearchEnabled(bool) {}
    void setLowLatency(bool) {}
    NimBLEClient *getNativeClient() const { return nullptr; }
    void onIncompatible(std::function<void(const String &)>) {}
};

#define NANOPBCOMM_BLE_SERVER_TRANSPORT_H
class BleServerTransport : public FakeLink {
  public:
    BleServerTransport() { Radio::instance->controller = this; }
    bool send(const uint8_t *data, size_t length) override { return Radio::instance->send(To::DISPLAY_, data, length); }
    void setAdvertisingEnabled(bool) {}
    void setInfo(const String &) {}
    bool isUpdating() const { return false; }
};

// Same order as in the real classes: the controller hears of the connection, then of the subscription, then the display.
inline void Radio::connect() {
    connected = true;
    controller->emitConnection(true);
    delay(100);
    displayListens = true;
    controller->emitConnection(true);
    delay(30);
    display->emitConnection(true);
}
inline void Radio::disconnect() {
    connected = displayListens = false;
    underway.clear();
    controller->emitConnection(false);
    display->emitConnection(false);
}
inline void Radio::deliver() {
    while (!underway.empty() && underway.front().arrivesUs <= board::nowUs) {
        const Message message = underway.front();
        underway.pop_front();
        FakeLink *receiver = message.to == To::CONTROLLER ? static_cast<FakeLink *>(controller) : display;
        receiver->emitData(message.bytes.data(), message.bytes.size());
    }
}

// The cable of other machines is never switched on.
#define NANOPBCOMM_BLE_OTA_SENDER_H
#define NANOPBCOMM_UART_TRANSPORT_H
#define NANOPBCOMM_UART_OTA_SENDER_H
#define NANOPBCOMM_UART_OTA_RECEIVER_H
#include <OtaSender.h>
struct NoOta : OtaSender {
    bool isLinkUp() const override { return false; }
    bool run(uint32_t, const uint8_t[MD5_LEN], const ReadFn &, const ProgressFn &) override { return false; }
};
struct BleOtaSender : NoOta {
    explicit BleOtaSender(BleClientTransport &) {}
};
struct NoSerial {
    template <class... T> void begin(T...) {}
    void setRxBufferSize(size_t) {}
    void setTxBufferSize(size_t) {}
    void onReceive(std::function<void()>) {}
};
inline NoSerial noSerial;
#define HardwareSerial NoSerial
#define Serial1 noSerial
#define SERIAL_8N1 0
namespace gm_uart {
constexpr uint32_t DEFAULT_BAUD = 0;
constexpr size_t RX_BUFFER_SIZE = 0, TX_BUFFER_SIZE = 0;
} // namespace gm_uart
struct UartTransport : FakeLink {
    explicit UartTransport(NoSerial &) {}
    bool send(const uint8_t *, size_t) override { return false; }
    void begin() {}
    void loop() {}
};
struct UartOtaSender : NoOta {
    explicit UartOtaSender(UartTransport &) {}
    void begin() {}
};
struct UartOtaReceiver {
    explicit UartOtaReceiver(UartTransport &) {}
    void begin() {}
    bool isUpdating() const { return false; }
    void onStart(std::function<void()>) {}
};
