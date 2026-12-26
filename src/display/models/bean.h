#ifndef BEAN_H
#define BEAN_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <algorithm>
#include <cmath>
#include <display/core/BeanLearning.h>
#include <display/models/profile.h>
#include <vector>

constexpr size_t MAX_BEAN_LOG = 6;
constexpr size_t MAX_BEAN_DRINKS = 4;    // what fits on the display
constexpr uint32_t NO_SHOT = UINT32_MAX; // shots are numbered from 0
constexpr float MIN_BEAN_TEMPERATURE = 70.0f;
constexpr float MAX_BEAN_TEMPERATURE = 100.0f;

// One change the machine made after a review, with what is needed to take it back.
struct BeanChange {
    learning::Step step = learning::Step::NONE;
    learning::Values before{};
    learning::Values after{};
    learning::Taste taste = learning::Taste::GOOD;
    learning::Strength strength = learning::Strength::GOOD;
    uint32_t shot = 0;
    uint32_t time = 0;           // when it was made; 0 = clock not set
    uint32_t revBefore = 0;      // recipe revision this change started from
    uint32_t revAfter = 0;       // and the one it made
    uint8_t failedBefore = 0;    // steps that were already known to make it worse
    bool revert = false;         // this change took an earlier one back
    uint32_t provenBy = NO_SHOT; // first shot made with it that was not worse
};

struct GrindAdvice {
    bool active = false;
    BeanChange change; // becomes the newest change once the grinder is set
};

// The recipe for one drink.
struct BeanDrink {
    String id;
    String name;
    String profileId;
    float temperature = 0; // difference from the profile in °C
    float start = 0;       // the difference it was set to by hand; learning stays near it
    float dose = 0;        // g in the basket
    float yield = 0;       // g in the cup
    float time = 0;        // extra seconds, set on the machine when it brews without a scale
    float grind = 0;       // own grind setting, 0 = the bag's
    uint32_t rev = 0;      // changes with every change to the recipe
    uint8_t failed = 0;    // bit per learning::Step that made the coffee worse
    uint32_t settled = 0;  // the revision that was reviewed as good, 0 = none
    GrindAdvice advice;
    std::vector<BeanChange> log; // newest first

    // Good as it is, so there is no need to ask for reviews. Any change to the recipe ends that.
    bool isSettled() const { return settled != 0 && settled == rev; }
};

struct Bean {
    String id;
    String name;
    String roast; // "light" | "medium" | "dark"
    float grind = 0;
    bool archived = false;
    uint32_t lastRev = 0;
    std::vector<BeanDrink> drinks;

    BeanDrink *drink(const String &drinkId) {
        for (auto &candidate : drinks) {
            if (candidate.id == drinkId)
                return &candidate;
        }
        return nullptr;
    }
    float grindOf(const BeanDrink &recipe) const { return recipe.grind > 0 ? recipe.grind : grind; }
    learning::Values values(const BeanDrink &recipe) const { return {recipe.temperature, recipe.yield, grindOf(recipe)}; }
};

// The weight in the cup if this dose were used; only a ratio depends on it.
inline float volumeWithDose(Profile profile, float dose) {
    profile.dose = dose;
    return profile.getTotalVolume();
}

// Changes the profile copy in memory to the recipe; the profile on disk stays as it is.
inline void applyRecipe(const BeanDrink &recipe, Profile &profile) {
    const auto shift = [&](float value) {
        return std::min(MAX_BEAN_TEMPERATURE, std::max(MIN_BEAN_TEMPERATURE, value + recipe.temperature));
    };
    if (recipe.temperature != 0) {
        profile.temperature = shift(profile.temperature);
        for (auto &phase : profile.phases) {
            if (phase.temperature > 0) // 0 = the profile's own
                phase.temperature = shift(phase.temperature);
        }
    }
    if (recipe.time != 0)
        profile.adjustDuration(recipe.time);
    if (recipe.dose > 0)
        profile.dose = recipe.dose;
    if (recipe.yield <= 0)
        return;
    const float total = profile.getTotalVolume();
    if (total <= 0) {
        // A profile that only knows time gets the weight as an extra way to stop.
        for (auto phase = profile.phases.rbegin(); phase != profile.phases.rend(); ++phase) {
            if (phase->phase == PhaseType::PHASE_TYPE_BREW) {
                phase->targets.push_back({TargetType::TARGET_TYPE_VOLUMETRIC, TargetOperator::GTE, recipe.yield});
                break;
            }
        }
        return;
    }
    const float factor = recipe.yield / total;
    for (auto &phase : profile.phases) {
        for (auto &target : phase.targets) {
            if (target.type == TargetType::TARGET_TYPE_VOLUMETRIC || target.type == TargetType::TARGET_TYPE_RATIO)
                target.value *= factor;
        }
    }
}

namespace bean_json {
inline const char *name(learning::Taste taste) {
    return taste == learning::Taste::SOUR ? "sour" : taste == learning::Taste::BITTER ? "bitter" : "balanced";
}
inline const char *name(learning::Strength strength) {
    return strength == learning::Strength::WEAK ? "weak" : strength == learning::Strength::STRONG ? "strong" : "balanced";
}
inline const char *name(learning::Step step) {
    static const char *const NAMES[] = {"none", "finer", "coarser", "warmer", "cooler", "less", "more"};
    return NAMES[static_cast<uint8_t>(step)];
}
inline bool parse(const String &text, learning::Taste &out) {
    for (auto value : {learning::Taste::SOUR, learning::Taste::GOOD, learning::Taste::BITTER}) {
        if (text == name(value)) {
            out = value;
            return true;
        }
    }
    return false;
}
inline bool parse(const String &text, learning::Strength &out) {
    for (auto value : {learning::Strength::WEAK, learning::Strength::GOOD, learning::Strength::STRONG}) {
        if (text == name(value)) {
            out = value;
            return true;
        }
    }
    return false;
}
inline learning::Step parseStep(const String &text) {
    for (uint8_t i = 1; i < learning::STEP_COUNT; i++) {
        if (text == name(static_cast<learning::Step>(i)))
            return static_cast<learning::Step>(i);
    }
    return learning::Step::NONE;
}

// NaN and infinity never get into a recipe.
inline float number(JsonVariantConst value) {
    const float parsed = value.as<float>();
    return std::isfinite(parsed) ? parsed : 0.0f;
}

inline void write(JsonObject obj, const learning::Values &values) {
    obj["temperature"] = values.temperature;
    obj["yield"] = values.yield;
    obj["grind"] = values.grind;
}
inline learning::Values readValues(JsonObjectConst obj) {
    return {number(obj["temperature"]), number(obj["yield"]), number(obj["grind"])};
}

inline void write(JsonObject obj, const BeanChange &change) {
    obj["step"] = name(change.step);
    write(obj["before"].to<JsonObject>(), change.before);
    write(obj["after"].to<JsonObject>(), change.after);
    obj["taste"] = name(change.taste);
    obj["strength"] = name(change.strength);
    obj["shot"] = change.shot;
    obj["time"] = change.time;
    obj["revBefore"] = change.revBefore;
    obj["revAfter"] = change.revAfter;
    obj["failedBefore"] = change.failedBefore;
    obj["revert"] = change.revert;
    if (change.provenBy != NO_SHOT)
        obj["provenBy"] = change.provenBy;
}
inline BeanChange readChange(JsonObjectConst obj) {
    BeanChange change;
    change.step = parseStep(obj["step"].as<String>());
    change.before = readValues(obj["before"]);
    change.after = readValues(obj["after"]);
    parse(obj["taste"].as<String>(), change.taste);
    parse(obj["strength"].as<String>(), change.strength);
    change.shot = obj["shot"] | 0u;
    change.time = obj["time"] | 0u;
    change.revBefore = obj["revBefore"] | 0u;
    change.revAfter = obj["revAfter"] | 0u;
    change.failedBefore = obj["failedBefore"] | 0;
    change.revert = obj["revert"] | false;
    change.provenBy = obj["provenBy"] | NO_SHOT;
    return change;
}
} // namespace bean_json

inline void writeBean(JsonObject obj, const Bean &bean) {
    obj["id"] = bean.id;
    obj["name"] = bean.name;
    obj["roast"] = bean.roast;
    obj["grind"] = bean.grind;
    obj["archived"] = bean.archived;
    obj["lastRev"] = bean.lastRev;
    auto drinks = obj["drinks"].to<JsonArray>();
    for (const auto &drink : bean.drinks) {
        auto item = drinks.add<JsonObject>();
        item["id"] = drink.id;
        item["name"] = drink.name;
        item["profileId"] = drink.profileId;
        item["temperature"] = drink.temperature;
        item["start"] = drink.start;
        item["dose"] = drink.dose;
        item["yield"] = drink.yield;
        item["time"] = drink.time;
        item["grind"] = drink.grind;
        item["rev"] = drink.rev;
        item["failed"] = drink.failed;
        item["settled"] = drink.settled;
        if (drink.advice.active)
            bean_json::write(item["advice"].to<JsonObject>(), drink.advice.change);
        auto log = item["log"].to<JsonArray>();
        for (const auto &change : drink.log)
            bean_json::write(log.add<JsonObject>(), change);
    }
}

inline bool parseBean(JsonObjectConst obj, Bean &bean) {
    bean = Bean{};
    if (!obj["name"].is<const char *>() || !obj["drinks"].is<JsonArrayConst>())
        return false;
    if (obj["id"].is<const char *>())
        bean.id = obj["id"].as<const char *>();
    bean.name = obj["name"].as<const char *>();
    bean.name.trim();
    if (bean.name.isEmpty())
        return false;
    bean.roast = obj["roast"] | "medium";
    if (bean.roast != "light" && bean.roast != "dark")
        bean.roast = "medium";
    bean.grind = std::max(0.0f, bean_json::number(obj["grind"]));
    bean.archived = obj["archived"] | false;
    bean.lastRev = obj["lastRev"] | 0u;
    for (JsonObjectConst item : obj["drinks"].as<JsonArrayConst>()) {
        if (!item["id"].is<const char *>() || !item["name"].is<const char *>() || !item["profileId"].is<const char *>())
            return false;
        BeanDrink drink;
        drink.id = item["id"].as<const char *>();
        drink.name = item["name"].as<const char *>();
        drink.name.trim();
        drink.profileId = item["profileId"].as<const char *>();
        if (drink.id.isEmpty() || drink.name.isEmpty() || drink.profileId.isEmpty() || bean.drink(drink.id) != nullptr ||
            bean.drinks.size() >= MAX_BEAN_DRINKS)
            return false;
        drink.temperature = std::min(15.0f, std::max(-15.0f, bean_json::number(item["temperature"])));
        drink.start = item["start"].is<float>() ? bean_json::number(item["start"]) : drink.temperature;
        drink.dose = std::min(40.0f, std::max(0.0f, bean_json::number(item["dose"])));
        drink.yield = std::min(300.0f, std::max(0.0f, bean_json::number(item["yield"])));
        drink.time = std::min(60.0f, std::max(-60.0f, bean_json::number(item["time"])));
        drink.grind = std::max(0.0f, bean_json::number(item["grind"]));
        drink.rev = item["rev"] | 0u;
        drink.failed = item["failed"] | 0;
        drink.settled = item["settled"] | 0u;
        if (item["advice"].is<JsonObjectConst>()) {
            drink.advice.active = true;
            drink.advice.change = bean_json::readChange(item["advice"]);
        }
        for (JsonObjectConst change : item["log"].as<JsonArrayConst>()) {
            if (drink.log.size() < MAX_BEAN_LOG)
                drink.log.push_back(bean_json::readChange(change));
        }
        bean.drinks.push_back(std::move(drink));
    }
    return !bean.drinks.empty();
}

#endif // BEAN_H
