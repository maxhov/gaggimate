#ifndef WIFIRETRY_H
#define WIFIRETRY_H

#include <cstdint>

constexpr uint32_t WIFI_RETRY_INTERVAL_MS = 60000;

// While the display runs its own access point: is it time to try the saved Wi-Fi again? After a power cut the display starts
// faster than most routers. A try scans all channels, so not while someone uses the access point or the machine is busy.
inline bool wifiRetryDue(uint32_t sinceLastTryMs, int accessPointClients, bool machineBusy) {
    return sinceLastTryMs >= WIFI_RETRY_INTERVAL_MS && accessPointClients == 0 && !machineBusy;
}

#endif // WIFIRETRY_H
