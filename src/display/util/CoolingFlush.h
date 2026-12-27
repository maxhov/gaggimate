// Works out how long to flush to bring the boiler back from steam to brew temperature, and learns it from every flush.
//
// The length is known before the water runs. Stopping at the right temperature does not work: on a Gaggia Classic E24
// the thermometer starts to fall 12 seconds after the cold water, and then goes on falling when the water has stopped.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

class CoolingFlush {
  public:
    // A normal flush at brew temperature first makes the reading rise by 4 °C, and that is no reason to cool.
    static constexpr float MIN_SURPLUS = 10.0f;
    static constexpr float MIN_SECONDS = 2.0f;
    static constexpr float MAX_SECONDS = 30.0f; // about 300 ml
    static constexpr float COLD_WATER = 20.0f;
    // Seconds of water that bring the boiler 63 % of the way to the temperature of the tank. The first flush should be
    // too short rather than too long: a second one is quicker than heating up again.
    static constexpr float DEFAULT_COOLING_TIME = 25.0f;
    static constexpr float MIN_COOLING_TIME = 10.0f;
    static constexpr float MAX_COOLING_TIME = 80.0f;
    // The reading is at its lowest within this time after the water.
    static constexpr float SETTLE_SECONDS = 30.0f;

    // Temperatures as shown; offset is what the thermometer on the boiler gives on top of that. 0: no cooling needed.
    static float secondsNeeded(float shown, float target, float offset, float coolingTime) {
        const float surplus = shown - target;
        if (!std::isfinite(surplus) || target <= 0.0f || surplus < MIN_SURPLUS || target + offset <= COLD_WATER)
            return 0.0f;
        const float seconds = valid(coolingTime) * timesCooled(shown + offset, target + offset);
        return std::clamp(seconds, MIN_SECONDS, MAX_SECONDS);
    }

    void start(float shown, float offset, float seconds) {
        phase = Phase::Water;
        useful = true;
        before = shown + offset;
        lowest = before;
        this->offset = offset;
        this->seconds = seconds;
    }

    void waterStopped(uint32_t now, float pressure) {
        if (phase != Phase::Water)
            return;
        phase = Phase::Settling;
        stoppedAt = now;
        useful = pressure <= OPEN_GROUP_PRESSURE;
    }

    // The flush was stopped, or something else now changes the temperature: there is nothing to learn from it, but the
    // water that did run still has to reach the thermometer.
    void disturb(uint32_t now) {
        waterStopped(now, 0.0f);
        useful = false;
    }

    // While this is true the reading does not say how hot the boiler really is.
    bool isRunning() const { return phase != Phase::Idle; }

    // Call for every measurement. True: the result is known, see learn().
    bool update(uint32_t now, float shown) {
        if (phase == Phase::Idle)
            return false;
        lowest = std::min(lowest, shown + offset);
        if (phase != Phase::Settling || now - stoppedAt < static_cast<uint32_t>(SETTLE_SECONDS * 1000.0f))
            return false;
        phase = Phase::Idle;
        return useful;
    }

    // The new cooling time. Moves half way, because one flush can be off: a hot group, or a cold tank.
    float learn(float coolingTime) const {
        const float old = valid(coolingTime);
        if (lowest <= COLD_WATER)
            return old;
        const float cooled = timesCooled(before, lowest);
        // Hardly any cooler: no water came through, and a longer flush will not help.
        if (cooled * MAX_COOLING_TIME < seconds)
            return old;
        const float measured = std::max(seconds / cooled, MIN_COOLING_TIME);
        return old + (measured - old) * 0.5f;
    }

  private:
    enum class Phase { Idle, Water, Settling };

    static constexpr float OPEN_GROUP_PRESSURE = 4.0f; // more than this: the water has to go through coffee

    // Cold water takes away more heat from a hotter boiler, so the temperature falls quickly first and slower later.
    static float timesCooled(float from, float to) { return std::log((from - COLD_WATER) / (to - COLD_WATER)); }

    static float valid(float coolingTime) {
        return coolingTime >= MIN_COOLING_TIME && coolingTime <= MAX_COOLING_TIME ? coolingTime : DEFAULT_COOLING_TIME;
    }

    Phase phase = Phase::Idle;
    bool useful = false;
    float before = 0.0f; // on the boiler
    float lowest = 0.0f; // on the boiler
    float offset = 0.0f;
    float seconds = 0.0f;
    uint32_t stoppedAt = 0;
};
