#ifndef OTASOURCE_H
#define OTASOURCE_H

#include <cstdint>
#include <cstring>

// Where the display gets its updates. Only these two repositories: the web UI has no login, so a free choice would let
// anyone on the network install any firmware.
constexpr char OTA_SOURCE_FORK[] = "fork";
constexpr char OTA_SOURCE_OFFICIAL[] = "official";

// Anything that is not a known source means the fork.
inline const char *otaSource(const char *name) {
    return name != nullptr && strcmp(name, OTA_SOURCE_OFFICIAL) == 0 ? OTA_SOURCE_OFFICIAL : OTA_SOURCE_FORK;
}

// The fork has a single rolling release (scripts/release.sh), so only the official source has channels.
inline const char *otaReleaseUrl(const char *source, const char *channel) {
    if (strcmp(otaSource(source), OTA_SOURCE_FORK) == 0)
        return "https://github.com/maxhov/gaggimate/releases/tag/nightly";
    return strcmp(channel, "latest") == 0 ? "https://github.com/jniebuhr/gaggimate/releases/latest"
                                          : "https://github.com/jniebuhr/gaggimate/releases/tag/nightly";
}

// This build cannot update the controller, and a display and controller with different protocol versions refuse to heat or brew.
// So a fork update must keep the protocol the display has now, or match the controller. 0 = unknown.
// An official version may differ: it updates the controller itself.
inline bool otaFitsController(const char *source, uint32_t release, uint32_t display, uint32_t controller) {
    if (strcmp(otaSource(source), OTA_SOURCE_OFFICIAL) == 0)
        return true;
    return release != 0 && (release == display || release == controller);
}

#endif // OTASOURCE_H
