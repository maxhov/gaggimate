#include "BeansPlugin.h"

#include <LittleFS.h>
#include <SD_MMC.h>
#include <ctime>
#include <display/core/Controller.h>
#include <display/core/Event.h>
#include <display/core/process/BrewProcess.h>
#include <display/plugins/ShotHistoryPlugin.h>
#include <display/plugins/WebSocketHandler.h>
#include <display/util/PsramAllocator.h>

BeansPlugin Beans;

namespace {
constexpr time_t CLOCK_IS_SET = 1600000000;
constexpr float MAX_DOSE_DIFFERENCE = 1.0f; // g; more is another recipe

uint32_t now() {
    const time_t seconds = time(nullptr);
    return seconds > CLOCK_IS_SET ? static_cast<uint32_t>(seconds) : 0;
}

bool near(float a, float b) { return std::fabs(a - b) < 0.05f; }

String shortNumber(float value) {
    String text(value, 2);
    while (text.endsWith("0"))
        text.remove(text.length() - 1);
    if (text.endsWith("."))
        text.remove(text.length() - 1);
    return text;
}

// Whether both make the same changes to the same profile.
bool sameRecipe(const BeanDrink &a, const BeanDrink &b) {
    return a.profileId == b.profileId && a.temperature == b.temperature && a.dose == b.dose && a.yield == b.yield &&
           a.time == b.time;
}

const char *name(learning::Outcome outcome) {
    static const char *const NAMES[] = {"keep", "change", "revert", "check-puck", "stuck", "too-cold", "too-short"};
    return NAMES[static_cast<uint8_t>(outcome)];
}

BeanBook::Selection selection(JsonVariantConst request) { return {request["bean"] | "", request["drink"] | ""}; }
} // namespace

void BeansPlugin::setup(Controller *_controller, PluginManager *pluginManager) {
    controller = _controller;
    FS *fs = &LittleFS;
    if (controller->isSDCard())
        fs = &SD_MMC;
    book.begin(fs, "/b");

    controller->getProfileManager()->setAdjuster([this](Profile &profile) { apply(profile); });
    pluginManager->on("profiles:profile:select", [this](Event const &event) { onProfileSelect(event.getString("id")); });
    const String selected = controller->getSettings().getSelectedProfile();
    onProfileSelect(selected); // a startup profile goes before the beans
    if (!book.active().bean.isEmpty())
        controller->getProfileManager()->selectProfile(selected);

    pluginManager->on("controller:brew:start", [this](Event const &) { onBrewStart(); });
    pluginManager->on("controller:brew:end", [this](Event const &) {
        std::lock_guard<std::mutex> guard(mutex);
        ended = running;
        running = {};
    });
    pluginManager->on("evt:history-shot-saved", [this](Event const &event) { onShotSaved(event); });
    pluginManager->on("controller:mode:change", [this](Event const &event) {
        const int mode = event.getInt("value");
        if (lastMode.exchange(mode) == MODE_STANDBY && mode != MODE_STANDBY)
            reviewSnoozed = grindSnoozed = false;
    });
    pluginManager->on("webui:ws:register", [this](Event const &e) { registerWsHandlers(e.getPointer<WebSocketHandler>("ws")); });
}

void BeansPlugin::apply(Profile &profile) {
    Bean bean;
    BeanDrink drink;
    const BeanBook::Selection recipe = book.active();
    const bool usesBeans = book.find(recipe, bean, drink) && drink.profileId == profile.id;
    if (usesBeans)
        applyRecipe(drink, profile);
    std::lock_guard<std::mutex> guard(mutex);
    appliedRecipe = usesBeans ? recipe : BeanBook::Selection{};
    appliedDrink = drink;
    appliedTemperature = profile.temperature;
    appliedDose = profile.dose;
    appliedVolume = profile.getTotalVolume();
    appliedDuration = profile.getTotalDuration();
}

// Loads the profile again when the recipe in it is not the current one anymore. Otherwise what was adjusted on the
// machine and not saved yet stays.
void BeansPlugin::reload() {
    ProfileManager *profiles = controller->getProfileManager();
    const String selected = controller->getSettings().getSelectedProfile();
    if (ProfileManager::isSystemProfile(selected))
        return; // cleaning; the profile from before comes back after it
    Bean bean;
    BeanDrink drink;
    const BeanBook::Selection recipe = book.active();
    const bool usesBeans = book.find(recipe, bean, drink);
    {
        std::lock_guard<std::mutex> guard(mutex);
        if (usesBeans ? recipe == appliedRecipe && sameRecipe(drink, appliedDrink) : appliedRecipe.bean.isEmpty())
            return;
    }
    if (usesBeans && profiles->selectProfile(drink.profileId))
        return;
    book.select({});
    const String own = book.ownProfile();
    if (own.isEmpty() || !profiles->selectProfile(own)) // deleted since then
        profiles->selectProfile(selected);
}

// Choosing another profile is choosing to stop using the beans, except for cleaning.
void BeansPlugin::onProfileSelect(const String &id) {
    if (ProfileManager::isSystemProfile(id))
        return;
    Bean bean;
    BeanDrink drink;
    if (book.find(book.active(), bean, drink)) {
        if (drink.profileId == id)
            return;
        book.select({});
    }
    book.rememberProfile(id);
}

bool BeansPlugin::select(const BeanBook::Selection &recipe) {
    const BeanBook::Selection before = book.active();
    Bean bean;
    BeanDrink drink;
    if (!recipe.bean.isEmpty() &&
        (!book.find(recipe, bean, drink) || !controller->getProfileManager()->profileExists(drink.profileId)))
        return false;
    if (!book.select(recipe))
        return false;
    if (recipe.bean.isEmpty()) {
        reload();
        return true;
    }
    if (controller->getProfileManager()->selectProfile(drink.profileId))
        return true;
    book.select(before);
    return false;
}

bool BeansPlugin::selectRecent() {
    const BeanBook::Selection recipe = book.recent();
    return !recipe.bean.isEmpty() && select(recipe);
}

void BeansPlugin::onBrewStart() {
    Shot shot;
    Bean bean;
    BeanDrink drink;
    const BeanBook::Selection recipe = book.active();
    const bool usesBeans = book.find(recipe, bean, drink);
    {
        std::lock_guard<std::recursive_mutex> processGuard(controller->getProcessLock());
        Process *process = controller->getProcess();
        if (process == nullptr || process->getType() != MODE_BREW)
            return;
        const Profile &profile = static_cast<BrewProcess *>(process)->profile;
        if (usesBeans && !profile.utility && profile.id == drink.profileId) {
            shot.recipe = recipe;
            std::lock_guard<std::mutex> guard(mutex);
            // The scale never reads exactly the recipe's dose, and with a ratio the weight in the cup follows it.
            const bool weighed =
                controller->getSettings().isSmartDoseActive() && std::fabs(profile.dose - appliedDose) <= MAX_DOSE_DIFFERENCE;
            const float volume = weighed ? volumeWithDose(profile, appliedDose) : profile.getTotalVolume();
            if (near(profile.temperature, appliedTemperature) && near(volume, appliedVolume) &&
                near(profile.getTotalDuration(), appliedDuration))
                shot.rev = drink.rev;
        }
    }
    std::lock_guard<std::mutex> guard(mutex);
    running = shot;
}

void BeansPlugin::onShotSaved(Event const &event) {
    Shot shot;
    {
        std::lock_guard<std::mutex> guard(mutex);
        shot = ended;
        ended = {};
    }
    const uint32_t id = event.getInt("id");
    Bean bean;
    BeanDrink drink;
    if (!book.find(shot.recipe, bean, drink))
        return;
    const auto reason = static_cast<PhaseExitReason>(event.getInt("reason"));
    const bool written = ShotHistory.updateNotes(id, [&](JsonDocument &notes) {
        notes["id"] = String(id);
        notes["beanType"] = bean.name;
        if (bean.grindOf(drink) > 0)
            notes["grindSetting"] = shortNumber(bean.grindOf(drink));
        auto facts = notes["bean"].to<JsonObject>();
        facts["id"] = bean.id;
        facts["drink"] = drink.id;
        facts["drinkName"] = drink.name;
        facts["rev"] = shot.rev;
        facts["seconds"] = event.getFloat("seconds");
        facts["temperatureError"] = event.getFloat("temperatureError");
        facts["weight"] = event.getFloat("weight");
        facts["byTime"] = reason == PhaseExitReason::DURATION || reason == PhaseExitReason::SAFETY;
        facts["byHand"] = reason == PhaseExitReason::ABORTED;
        facts["learned"] = false;
        return true;
    });
    if (!written)
        return;
    reviewSnoozed = grindSnoozed = false;
    book.shotSaved(id, shot.recipe);
}

BeansPlugin::Reviewed BeansPlugin::review(uint32_t shot, learning::Taste taste, learning::Strength strength) {
    Reviewed answer;
    const bool written = ShotHistory.updateNotes(shot, [&](JsonDocument &notes) {
        notes["id"] = String(shot);
        notes["balanceTaste"] = bean_json::name(taste);
        notes["strength"] = bean_json::name(strength);
        auto facts = notes["bean"].as<JsonObject>();
        if (facts.isNull())
            return true; // made without beans
        if (facts["learned"] | false) {
            answer.result.found = answer.result.outdated = true;
            return true;
        }
        BeanBook::Review review;
        review.shot = shot;
        review.recipe = {facts["id"] | "", facts["drink"] | ""};
        review.rev = facts["rev"] | 0u;
        review.facts.seconds = facts["seconds"] | 0.0f;
        review.facts.temperatureError = facts["temperatureError"] | 0.0f;
        review.facts.weight = facts["weight"] | 0.0f;
        const float weighed = notes["doseOut"].as<String>().toFloat(); // typed in by hand, for a shot without a scale
        if (weighed > 0)
            review.facts.weight = weighed;
        review.facts.endedByTime = facts["byTime"] | false;
        review.facts.stoppedByHand = facts["byHand"] | false;
        review.taste = taste;
        review.strength = strength;
        review.time = now();
        answer.result = book.review(review);
        // Without a change you may still think again and review it differently.
        facts["learned"] =
            answer.result.found && !answer.result.outdated &&
            (answer.result.outcome == learning::Outcome::ADJUST || answer.result.outcome == learning::Outcome::REVERT);
        return true;
    });
    reload(); // also when the notes could not be written: the recipe may have changed already
    if (!written && ShotHistory.shotExists(shot))
        answer.error = "The notes could not be saved";
    else if (answer.result.failed)
        answer.error = "The recipe could not be saved";
    if (answer.error != nullptr) {
        reviewSnoozed = true; // the shot still waits for its review
        return answer;
    }
    book.forgetReview(shot);
    if (!written) {
        answer.error = "Shot not found";
        return answer;
    }
    grindSnoozed = false;
    return answer;
}

bool BeansPlugin::undo(const BeanBook::Selection &recipe) {
    uint32_t shot = 0;
    if (!book.undo(recipe, shot))
        return false;
    // Its review may be done again.
    ShotHistory.updateNotes(shot, [](JsonDocument &notes) {
        if (!notes["bean"].is<JsonObject>())
            return false;
        notes["bean"]["learned"] = false;
        return true;
    });
    reload();
    return true;
}

bool BeansPlugin::grindDone(const BeanBook::Selection &recipe) { return book.grindDone(recipe); }

bool BeansPlugin::saveAdjusted(const Profile &profile) {
    const BeanBook::Selection recipe = book.active();
    Bean bean;
    BeanDrink drink;
    Profile original;
    if (!book.find(recipe, bean, drink) || drink.profileId != profile.id)
        return false;
    if (!controller->getProfileManager()->loadProfile(profile.id, original))
        return true; // never write the recipe's values into the profile
    // What is not adjusted keeps its exact value.
    const float volume = profile.getTotalVolume();
    float temperature, time;
    {
        std::lock_guard<std::mutex> guard(mutex);
        temperature =
            near(profile.temperature, appliedTemperature) ? drink.temperature : profile.temperature - original.temperature;
        time = near(profile.getTotalDuration(), appliedDuration) ? drink.time
                                                                 : profile.getTotalDuration() - original.getTotalDuration();
        if (volume > 0 && !near(volume, appliedVolume)) // a recipe always has a weight, also when its target was removed
            drink.yield = volume;
    }
    if (book.adjust(recipe, temperature, profile.dose, drink.yield, time))
        controller->getProfileManager()->selectProfile(drink.profileId);
    return true;
}

BeansPlugin::Prompt BeansPlugin::nextPrompt() {
    if (book.active().bean.isEmpty())
        return Prompt::NONE; // nothing about beans while they are not in use
    Bean bean;
    BeanDrink drink;
    const BeanBook::Pending pending = book.pending();
    const bool settled = book.find(pending.recipe, bean, drink) && drink.isSettled();
    if (pending.shot != NO_SHOT && !settled && !reviewSnoozed && pending.asks < MAX_REVIEW_ASKS) {
        if (ShotHistory.shotExists(pending.shot))
            return Prompt::REVIEW;
        book.forgetReview(pending.shot);
    }
    if (!grindSnoozed && book.find(book.active(), bean, drink) && drink.advice.active)
        return Prompt::GRIND;
    return Prompt::NONE;
}

void BeansPlugin::snooze(Prompt prompt) {
    if (prompt == Prompt::REVIEW)
        reviewSnoozed = true;
    else if (prompt == Prompt::GRIND)
        grindSnoozed = true;
}

void BeansPlugin::writeState(JsonDocument &doc) const {
    doc["version"] = book.version();
    auto beans = doc["beans"].to<JsonArray>();
    for (const auto &bean : book.list())
        writeBean(beans.add<JsonObject>(), bean);
    const BeanBook::Selection active = book.active();
    if (!active.bean.isEmpty()) {
        doc["active"]["bean"] = active.bean;
        doc["active"]["drink"] = active.drink;
    } else {
        doc["active"] = nullptr;
    }
    const BeanBook::Selection recent = book.recent();
    if (!recent.bean.isEmpty()) {
        doc["last"]["bean"] = recent.bean;
        doc["last"]["drink"] = recent.drink;
    } else {
        doc["last"] = nullptr;
    }
    const BeanBook::Pending pending = book.pending();
    if (pending.shot != NO_SHOT) {
        doc["pending"]["shot"] = pending.shot;
        doc["pending"]["bean"] = pending.recipe.bean;
        doc["pending"]["drink"] = pending.recipe.drink;
    } else {
        doc["pending"] = nullptr;
    }
    doc["askReviews"] = book.asksReviews();
    doc["grinder"]["step"] = book.grinder().step;
    doc["grinder"]["lowerIsFiner"] = book.grinder().lowerIsFiner;
}

void BeansPlugin::registerWsHandlers(WebSocketHandler *ws) {
    if (ws == nullptr)
        return;
    // Every answer carries the whole state, so the page never shows half a change.
    using Action = std::function<const char *(JsonDocument &, JsonDocument &)>; // returns an error text or nullptr
    const auto handle = [this, ws](const char *type, const Action &action) {
        ws->registerRequestHandler(
            String("req:beans:") + type, [this, ws, type, action](uint32_t clientId, JsonDocument &request) {
                JsonDocument response(&psramAllocator);
                response["tp"] = String("res:beans:") + type;
                response["rid"] = request["rid"];
                const char *error = controller->isUpdating() ? "Update in progress" : action(request, response);
                if (error != nullptr)
                    response["error"] = error;
                writeState(response);
                ws->sendJson(clientId, response);
            });
    };
    handle("list", [](JsonDocument &, JsonDocument &) { return nullptr; });
    handle("save", [this](JsonDocument &request, JsonDocument &response) -> const char * {
        for (JsonObjectConst drink : request["beans"]["drinks"].as<JsonArrayConst>()) {
            if (ProfileManager::isSystemProfile(drink["profileId"].as<String>()))
                return "Cleaning profiles are not for beans";
        }
        Bean stored;
        const char *error = book.save(request["beans"].as<JsonObjectConst>(), stored);
        if (error == nullptr) {
            response["id"] = stored.id;
            reload();
        }
        return error;
    });
    handle("delete", [this](JsonDocument &request, JsonDocument &) -> const char * {
        const String id = request["id"] | "";
        if (!book.remove(id))
            return "Delete failed";
        reload();
        return nullptr;
    });
    handle("select", [this](JsonDocument &request, JsonDocument &) -> const char * {
        return select(selection(request)) ? nullptr : "Profile not found";
    });
    handle("grinder", [this](JsonDocument &request, JsonDocument &) -> const char * {
        return book.setGrinder({request["step"] | 0.0f, request["lowerIsFiner"] | true}) ? nullptr : "Invalid grinder step";
    });
    handle("reviews", [this](JsonDocument &request, JsonDocument &) -> const char * {
        if (!request["ask"].is<bool>())
            return "Invalid value";
        return book.setAsksReviews(request["ask"].as<bool>()) ? nullptr : "Save failed";
    });
    handle("undo", [this](JsonDocument &request, JsonDocument &) -> const char * {
        return undo(selection(request)) ? nullptr : "Nothing to undo";
    });
    handle("grind-done", [this](JsonDocument &request, JsonDocument &) -> const char * {
        return grindDone(selection(request)) ? nullptr : "No grind advice";
    });
    handle("review", [this](JsonDocument &request, JsonDocument &response) -> const char * {
        learning::Taste taste;
        learning::Strength strength;
        if (!bean_json::parse(request["taste"].as<String>(), taste) ||
            !bean_json::parse(request["strength"].as<String>(), strength))
            return "Invalid review";
        const Reviewed reviewed = review(request["shot"] | NO_SHOT, taste, strength);
        auto result = response["result"].to<JsonObject>();
        result["found"] = reviewed.result.found;
        result["outdated"] = reviewed.result.outdated;
        result["outcome"] = name(reviewed.result.outcome);
        result["step"] = bean_json::name(reviewed.result.step);
        bean_json::write(result["before"].to<JsonObject>(), reviewed.result.before);
        bean_json::write(result["after"].to<JsonObject>(), reviewed.result.after);
        return reviewed.error;
    });
    // The page looks again when this number changes, whoever changed something.
    ws->registerStatusProvider([this](JsonDocument &doc) { doc["bv"] = book.version(); });
}
