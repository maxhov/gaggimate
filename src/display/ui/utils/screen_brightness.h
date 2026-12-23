#ifndef SCREEN_BRIGHTNESS_H
#define SCREEN_BRIGHTNESS_H

#include <algorithm>
#include <cstdint>

// Brightness levels are 0 (dark) to 16 (full), as in Settings.
constexpr int FAULT_MIN_BRIGHTNESS = 8;       // half brightness: red text is hard to read below that
constexpr uint32_t MIN_STANDBY_LIT_MS = 3000; // the first tap lights standby: leave time for the second, which wakes the machine

struct BrightnessSettings {
    int main = 16;
    int standby = 0;
    uint32_t standbyTimeoutMs = 60000;
    int idle = 4;
    uint32_t idleTimeoutMs = 120000; // 0 = never dim
};

struct BrightnessState {
    bool amoled = false;         // idle dimming is for panels that can burn in
    bool busy = false;           // a process, hot water, update or autotune is running
    bool fault = false;          // the standby screen shows an error
    bool standbyScreen = false;  // standby screen is showing
    bool enteredDimmed = false;  // the screen was already dimmed for being idle when standby appeared
    uint32_t sinceStandbyMs = 0; // since the standby screen, or a new error on it, appeared
    uint32_t sinceTouchMs = 0;
    uint32_t sinceActionMs = 0; // since the machine last did or was told something
};

// Nobody touched the screen or used the machine for the idle timeout.
inline bool isIdle(const BrightnessState &state, const BrightnessSettings &settings) {
    return state.amoled && !state.busy && !state.fault && settings.idleTimeoutMs > 0 &&
           std::min(state.sinceTouchMs, state.sinceActionMs) >= settings.idleTimeoutMs;
}

inline int screenBrightness(const BrightnessState &state, const BrightnessSettings &settings) {
    const int main = std::max(settings.main, 1); // 0 would black out every screen for good
    if (state.busy)
        return main;
    const bool standbyExpired =
        std::min(state.sinceStandbyMs, state.sinceTouchMs) >= std::max(settings.standbyTimeoutMs, MIN_STANDBY_LIT_MS);
    if (state.fault)
        return std::max(standbyExpired ? std::min(settings.standby, main) : main, FAULT_MIN_BRIGHTNESS);

    const int level = state.standbyScreen && standbyExpired ? settings.standby : main;
    // Automatic standby counts as a machine action, but nobody is there: stay dimmed until a touch.
    const bool stillUnattended = state.amoled && state.standbyScreen && state.enteredDimmed && settings.idleTimeoutMs > 0 &&
                                 state.sinceTouchMs > state.sinceStandbyMs;
    return isIdle(state, settings) || stillUnattended ? std::min(level, settings.idle) : level;
}

// True when the next tap should only light the screen, not press what is under the finger.
// Not when the screen is as bright as ever: then nothing tells the user that a first tap is needed.
inline bool tapOnlyWakes(const BrightnessState &state, const BrightnessSettings &settings) {
    return screenBrightness(state, settings) < std::max(settings.main, 1);
}

#endif // SCREEN_BRIGHTNESS_H
