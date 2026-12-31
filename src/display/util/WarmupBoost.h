// Makes a cold machine ready sooner. The boiler of a Gaggia Classic is hot in 2.5 minutes, but the metal of the group
// takes over ten, because the heat only flows there as fast as the boiler is hotter. So the boiler first gets hotter
// than needed; a flush then brings it back to brew temperature.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

class WarmupBoost {
  public:
    // Temperatures as shown on the screen.
    static constexpr float COLD = 45.0f;       // a boiler hotter than this was in use not long ago, so the group is warm too
    static constexpr float EXTRA = 15.0f;      // more than CoolingFlush::MIN_SURPLUS, so the next flush cools the boiler
    static constexpr float HOTTEST = 115.0f;   // the controller switches off at 170 °C, offset included
    static constexpr float MIN_TARGET = 80.0f; // for less than this the water would stay too hot for too long
    static constexpr float TOO_HOT = 6.0f;     // above the target; a normal flush gives 4 °C
    static constexpr int MAX_MINUTES = 8;
    static constexpr uint32_t MAX_HEATING_MS = 10 * 60000;

    // The machine leaves standby. The first measurement tells if it is cold.
    void arm() { phase = Phase::Armed; }
    void stop() { phase = Phase::Idle; }

    // Call for every measurement. The minutes count from when the boiler is hot; 0: switched off.
    void update(uint32_t now, float shown, float target, int minutes) {
        if (phase == Phase::Idle)
            return;
        if (phase == Phase::Hot) {
            if (shown <= target + TOO_HOT)
                stop();
        } else if (minutes <= 0 || target < MIN_TARGET) {
            phase = isRunning() ? Phase::Hot : Phase::Idle;
        } else if (phase == Phase::Armed) {
            phase = shown < COLD ? Phase::Heating : Phase::Idle;
            since = now;
        } else if (phase == Phase::Heating) {
            if (shown >= target + extra(target) - REACHED) {
                phase = Phase::Holding;
                since = now;
            } else if (now - since >= MAX_HEATING_MS) {
                phase = Phase::Hot;
            }
        } else if (now - since >= toMs(minutes)) {
            phase = Phase::Hot;
        }
    }

    bool isRunning() const { return phase == Phase::Heating || phase == Phase::Holding; }

    // The extra heat is over, but the boiler still has to cool: a flush is quickest.
    bool isTooHot() const { return phase == Phase::Hot; }

    // What comes on top of the target temperature.
    float extra(float target) const { return isRunning() ? std::clamp(HOTTEST - target, 0.0f, EXTRA) : 0.0f; }

    // Rounded up; heating up is not counted.
    int minutesLeft(uint32_t now, int minutes) const {
        if (!isRunning())
            return 0;
        const uint32_t held = phase == Phase::Holding ? now - since : 0;
        return held >= toMs(minutes) ? 1 : static_cast<int>((toMs(minutes) - held + 59999) / 60000);
    }

  private:
    enum class Phase { Idle, Armed, Heating, Holding, Hot };

    static constexpr float REACHED = 2.0f;

    static uint32_t toMs(int minutes) { return static_cast<uint32_t>(std::max(minutes, 0)) * 60000; }

    Phase phase = Phase::Armed; // after switching the power on
    uint32_t since = 0;
};
