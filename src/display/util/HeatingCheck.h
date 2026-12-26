// Notices that the heater is on but the boiler does not get warmer. A thermometer that came off the boiler keeps giving
// valid, much too low values, so the controller sees no error and goes on heating at full power.
#pragma once

#include <algorithm>
#include <cstdint>

class HeatingCheck {
  public:
    // At full power a Gaggia Classic gets 40 °C warmer in this time, even when it starts cold.
    static constexpr float SECONDS_WITHOUT_RISE = 30.0f;
    // Cold water and steam can take all the heat of a boiler that works.
    static constexpr float SECONDS_WITH_WATER_OR_STEAM = 180.0f;
    static constexpr float RISE = 10.0f;
    // Less power than this can be what it takes to keep the temperature.
    static constexpr float HOLDING_POWER = 80.0f;

    // For when no heat is asked for.
    void reset() { started = false; }

    // Call for every measurement; temperature as the thermometer gives it, power in percent. True: switch the heater off.
    bool update(uint32_t now, float temperature, float heaterPower, bool waterMoves) {
        if (!started) {
            started = true;
            lowest = temperature;
            wasted = wastedDry = 0.0f;
            last = now;
            return false;
        }
        const float seconds = std::min((now - last) / 1000.0f, MAX_GAP_SECONDS);
        last = now;
        lowest = std::min(lowest, temperature);
        if (temperature >= lowest + RISE) {
            lowest = temperature;
            wasted = wastedDry = 0.0f;
        }
        const float effort = (heaterPower - HOLDING_POWER) / (100.0f - HOLDING_POWER) * seconds; // negative counts back
        wasted = std::max(0.0f, wasted + effort);
        if (!waterMoves && temperature < 100.0f)
            wastedDry = std::max(0.0f, wastedDry + effort);
        return wastedDry >= SECONDS_WITHOUT_RISE || wasted >= SECONDS_WITH_WATER_OR_STEAM;
    }

  private:
    static constexpr float MAX_GAP_SECONDS = 1.0f; // time without measurements says nothing

    bool started = false;
    uint32_t last = 0;
    float lowest = 0.0f;
    // Seconds at full power without result: all of them, and those without water or steam.
    float wasted = 0.0f;
    float wastedDry = 0.0f;
};
