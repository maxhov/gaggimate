#ifndef NETWORKMEMORY_H
#define NETWORKMEMORY_H

#include <cstddef>

// Six connections of a browser can have 24 packets under way. By default each takes 1.5 KB of internal memory in the network
// stack and another 1.6 KB in the Wi-Fi driver, together twice as much as there is: Wi-Fi then stops for seconds.
namespace network_memory {

constexpr size_t PACKET_SIZE = 512;
constexpr int MAX_SEND_BUFFERS = 8; // 13 KB at most, only while sending; 16 left less than 1 KB free

// Smaller requests are the bookkeeping of connections, which stays in fast memory.
constexpr bool isPacket(size_t size) { return size >= PACKET_SIZE; }

// Past the limit the network stack keeps a packet and sends it a moment later.
template <typename Config> void limitSendBuffers(Config &config) {
    if (config.dynamic_tx_buf_num > MAX_SEND_BUFFERS)
        config.dynamic_tx_buf_num = MAX_SEND_BUFFERS;
}

} // namespace network_memory

#endif // NETWORKMEMORY_H
