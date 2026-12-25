#ifndef BEANLEARNING_H
#define BEANLEARNING_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// What to change after a review. One small step at a time; see docs/superpowers/specs/2026-12-24-beans-design.md.
namespace learning {

enum class Taste : uint8_t { SOUR, GOOD, BITTER };
enum class Strength : uint8_t { WEAK, GOOD, STRONG };
enum class Step : uint8_t { NONE, FINER, COARSER, WARMER, COOLER, LESS, MORE };
constexpr uint8_t STEP_COUNT = 7;

enum class Speed : uint8_t { NORMAL, FAST, SLOW };

enum class Outcome : uint8_t {
    KEEP,       // good as it is
    ADJUST,     // one value changes
    REVERT,     // the last change made it worse and is taken back
    CHECK_PUCK, // bitter and weak: the water found a way around the coffee
    STUCK,      // every step was tried or is at its limit
    TOO_COLD,   // the shot says nothing about the recipe
    TOO_SHORT,
};

struct Values {
    float temperature = 0; // difference from the profile
    float yield = 0;
    float grind = 0; // 0 = unknown
};

struct Shot {
    float seconds = 0;
    float temperatureError = 0; // average measured minus target
    float weight = 0;           // g in the cup, 0 = unknown
    bool endedByTime = false;
    bool stoppedByHand = false;
};

struct Grinder {
    float step = 0.2f;
    bool lowerIsFiner = true;
};

// The change that made the recipe of the reviewed shot.
struct Previous {
    Step step = Step::NONE;
    float amount = 0;
    uint8_t problems = 0; // of the review that led to it
    bool proven = false;  // another shot with it was not worse, so it stays
};

struct Input {
    Taste taste = Taste::GOOD;
    Strength strength = Strength::GOOD;
    Shot shot;
    Values values;
    float dose = 0;
    float start = 0; // temperature difference that was set by hand
    uint8_t failed = 0;
    Previous previous;
    Grinder grinder;
};

struct Decision {
    Outcome outcome = Outcome::KEEP;
    Step step = Step::NONE;
    Values values; // the recipe after it
};

constexpr float FAST_SECONDS = 22;
constexpr float SLOW_SECONDS = 45;
constexpr float MIN_SECONDS = 15;
constexpr float MAX_COLD = 2;
constexpr float MAX_TEMPERATURE_CHANGE = 3;
constexpr float MIN_RATIO = 1.5f;
constexpr float MAX_RATIO = 2.5f;

inline uint8_t mask(Step step) { return static_cast<uint8_t>(1u << static_cast<uint8_t>(step)); }

inline uint8_t problems(Taste taste, Strength strength) {
    return (taste != Taste::GOOD ? 1 : 0) + (strength != Strength::GOOD ? 1 : 0);
}

inline Step opposite(Step step) {
    switch (step) {
    case Step::FINER:
        return Step::COARSER;
    case Step::COARSER:
        return Step::FINER;
    case Step::WARMER:
        return Step::COOLER;
    case Step::COOLER:
        return Step::WARMER;
    case Step::LESS:
        return Step::MORE;
    case Step::MORE:
        return Step::LESS;
    default:
        return Step::NONE;
    }
}

inline bool isGrind(Step step) { return step == Step::FINER || step == Step::COARSER; }

inline Speed speedOf(const Shot &shot, float yield) {
    if (shot.endedByTime) { // always the same time, so only the weight tells how fast the water went through
        if (shot.weight <= 0 || yield <= 0)
            return Speed::NORMAL;
        return shot.weight > yield * 1.2f ? Speed::FAST : shot.weight < yield * 0.8f ? Speed::SLOW : Speed::NORMAL;
    }
    return shot.seconds < FAST_SECONDS ? Speed::FAST : shot.seconds > SLOW_SECONDS ? Speed::SLOW : Speed::NORMAL;
}

struct Options {
    Step first;
    Step second;
};

inline Options optionsFor(Taste taste, Strength strength, Speed speed) {
    if (taste == Taste::SOUR && strength == Strength::WEAK)
        return {Step::FINER, Step::WARMER};
    if (taste == Taste::SOUR && strength == Strength::STRONG)
        return {Step::MORE, Step::WARMER};
    if (taste == Taste::BITTER && strength == Strength::STRONG)
        return {Step::COARSER, Step::COOLER};
    if (taste == Taste::SOUR) {
        return speed == Speed::FAST   ? Options{Step::FINER, Step::WARMER}
               : speed == Speed::SLOW ? Options{Step::WARMER, Step::MORE}
                                      : Options{Step::WARMER, Step::FINER};
    }
    if (taste == Taste::BITTER) {
        return speed == Speed::SLOW   ? Options{Step::COARSER, Step::COOLER}
               : speed == Speed::FAST ? Options{Step::COOLER, Step::LESS}
                                      : Options{Step::COOLER, Step::COARSER};
    }
    return strength == Strength::WEAK ? Options{Step::LESS, Step::FINER} : Options{Step::MORE, Step::COARSER};
}

inline float tenth(float value) { return std::round(value * 10.0f) / 10.0f; }

// Takes the step if the limits allow it.
inline bool take(Step step, const Input &input, Values &out) {
    if (step == Step::NONE || (input.failed & mask(step)) != 0)
        return false;
    out = input.values;
    const bool back = input.previous.step != Step::NONE && input.previous.step == opposite(step);

    if (isGrind(step)) {
        if (back) // a grinder has no half steps
            return false;
        if (out.grind > 0) {
            const float amount = (step == Step::FINER) == input.grinder.lowerIsFiner ? -input.grinder.step : input.grinder.step;
            out.grind = std::round((out.grind + amount) * 100.0f) / 100.0f;
            return out.grind > 0;
        }
        return true;
    }

    const bool heat = step == Step::WARMER || step == Step::COOLER;
    const float smallest = heat ? 0.5f : 1.0f;
    float amount = heat ? 1.0f : std::min(3.0f, std::max(2.0f, std::round(out.yield * 0.07f)));
    if (back) {
        if (input.previous.amount <= smallest)
            return false;
        amount = std::max(smallest, input.previous.amount / 2);
    }
    if (heat) {
        out.temperature = tenth(out.temperature + (step == Step::WARMER ? amount : -amount));
        return std::fabs(out.temperature - input.start) <= MAX_TEMPERATURE_CHANGE + 0.01f;
    }
    if (out.yield <= 0)
        return false;
    out.yield = tenth(out.yield + (step == Step::MORE ? amount : -amount));
    if (input.dose <= 0)
        return out.yield >= 10;
    // Outside the limits because it was set so by hand: still allowed to come closer.
    return step == Step::MORE ? out.yield <= input.dose * MAX_RATIO + 0.01f : out.yield >= input.dose * MIN_RATIO - 0.01f;
}

inline Decision decide(const Input &input) {
    Decision decision;
    decision.values = input.values;
    if (input.shot.temperatureError < -MAX_COLD) {
        decision.outcome = Outcome::TOO_COLD;
        return decision;
    }
    if (input.shot.stoppedByHand &&
        (input.shot.seconds < MIN_SECONDS || (input.shot.weight > 0 && input.shot.weight < input.values.yield * 0.8f))) {
        decision.outcome = Outcome::TOO_SHORT;
        return decision;
    }
    const uint8_t now = problems(input.taste, input.strength);
    if (now == 0)
        return decision;
    if (input.previous.step != Step::NONE && !input.previous.proven && now > input.previous.problems) {
        decision.outcome = Outcome::REVERT;
        decision.step = opposite(input.previous.step);
        return decision; // the caller knows the values from before
    }
    if (input.taste == Taste::BITTER && input.strength == Strength::WEAK) {
        decision.outcome = Outcome::CHECK_PUCK;
        return decision;
    }
    const Options options = optionsFor(input.taste, input.strength, speedOf(input.shot, input.values.yield));
    for (Step step : {options.first, options.second}) {
        Values values;
        if (take(step, input, values)) {
            decision.outcome = Outcome::ADJUST;
            decision.step = step;
            decision.values = values;
            return decision;
        }
    }
    decision.outcome = Outcome::STUCK;
    return decision;
}

} // namespace learning

#endif // BEANLEARNING_H
