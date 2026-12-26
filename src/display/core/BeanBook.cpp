#include "BeanBook.h"

#include <display/core/utils.h>
#include <display/util/FsUtil.h>
#include <display/util/PsramAllocator.h>

using learning::Outcome;
using learning::Step;

namespace {
constexpr const char *STATE_FILE = "/state.json";

bool same(float a, float b) { return std::fabs(a - b) < 0.001f; }

float amountOf(const BeanChange &change) {
    switch (change.step) {
    case Step::WARMER:
    case Step::COOLER:
        return std::fabs(change.after.temperature - change.before.temperature);
    case Step::LESS:
    case Step::MORE:
        return std::fabs(change.after.yield - change.before.yield);
    default:
        return std::fabs(change.after.grind - change.before.grind);
    }
}

} // namespace

void BeanBook::begin(fs::FS *fileSystem, const String &directory) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    fs = fileSystem;
    dir = directory;
    beans.clear();
    if (!fs->exists(dir))
        fs->mkdir(dir);
    fs_util::finishWrites(*fs, dir);

    std::vector<String> paths;
    File root = fs->open(dir);
    if (root && root.isDirectory()) {
        for (File file = root.openNextFile(); file; file = root.openNextFile()) {
            const String name = file.name();
            const String base = name.substring(name.lastIndexOf('/') + 1);
            if (base.endsWith(".json") && !fs_util::isHiddenPath(base) && "/" + base != STATE_FILE)
                paths.push_back(dir + "/" + base);
            file.close();
        }
    }
    root.close();
    std::sort(paths.begin(), paths.end(), [](const String &a, const String &b) { return a < b; });
    for (const String &path : paths) {
        JsonDocument doc(&psramAllocator);
        Bean loaded;
        if (beans.size() < MAX_BEANS && fs_util::readJson(*fs, path, doc) && parseBean(doc.as<JsonObjectConst>(), loaded) &&
            path == dir + "/" + loaded.id + ".json")
            beans.push_back(std::move(loaded));
        else
            ESP_LOGW("BeanBook", "Skipping %s", path.c_str());
    }

    JsonDocument state(&psramAllocator);
    if (fs_util::readJson(*fs, dir + STATE_FILE, state)) {
        selected = {state["bean"] | "", state["drink"] | ""};
        lastSelected = {state["last"]["bean"] | "", state["last"]["drink"] | ""};
        lastProfile = state["profile"] | "";
        waiting.shot = state["pending"]["shot"] | NO_SHOT;
        waiting.recipe = {state["pending"]["bean"] | "", state["pending"]["drink"] | ""};
        waiting.asks = state["pending"]["asks"] | 0;
        askReviews = state["askReviews"] | true;
        const float step = bean_json::number(state["grinder"]["step"]);
        if (step > 0)
            grinderSettings = {step, state["grinder"]["lowerIsFiner"] | true};
    }
    if (!usable(selected))
        selected = {};
    if (!selected.bean.isEmpty())
        lastSelected = selected; // also from before it was stored
    changes++;
}

std::vector<Bean> BeanBook::list() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return beans;
}

bool BeanBook::find(const Selection &recipe, Bean &foundBean, BeanDrink &foundDrink) const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    for (const auto &candidate : beans) {
        if (candidate.id != recipe.bean)
            continue;
        foundBean = candidate;
        const BeanDrink *drink = foundBean.drink(recipe.drink);
        if (drink == nullptr)
            return false;
        foundDrink = *drink;
        return true;
    }
    return false;
}

BeanBook::Selection BeanBook::active() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return selected;
}

BeanBook::Selection BeanBook::recent() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return usable(lastSelected) ? lastSelected : Selection{};
}

String BeanBook::ownProfile() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return lastProfile;
}

void BeanBook::rememberProfile(const String &id) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if (lastProfile == id)
        return;
    lastProfile = id;
    storeState();
}

BeanBook::Pending BeanBook::pending() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return waiting;
}

bool BeanBook::asksReviews() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return askReviews;
}

learning::Grinder BeanBook::grinder() const {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    return grinderSettings;
}

Bean *BeanBook::bean(const String &id) {
    for (auto &candidate : beans) {
        if (candidate.id == id)
            return &candidate;
    }
    return nullptr;
}

bool BeanBook::usable(const Selection &recipe) const {
    Bean found;
    BeanDrink drink;
    return find(recipe, found, drink) && !found.archived;
}

bool BeanBook::store(const Bean &changed) {
    JsonDocument doc(&psramAllocator);
    writeBean(doc.to<JsonObject>(), changed);
    if (fs == nullptr || !fs_util::writeJson(*fs, dir + "/" + changed.id + ".json", doc)) {
        ESP_LOGE("BeanBook", "Could not save %s", changed.id.c_str());
        return false;
    }
    if (Bean *known = bean(changed.id))
        *known = changed;
    else
        beans.push_back(changed);
    changes++;
    return true;
}

bool BeanBook::storeState() {
    changes++;
    JsonDocument doc(&psramAllocator);
    doc["bean"] = selected.bean;
    doc["drink"] = selected.drink;
    doc["last"]["bean"] = lastSelected.bean;
    doc["last"]["drink"] = lastSelected.drink;
    doc["profile"] = lastProfile;
    doc["pending"]["shot"] = waiting.shot;
    doc["pending"]["bean"] = waiting.recipe.bean;
    doc["pending"]["drink"] = waiting.recipe.drink;
    doc["pending"]["asks"] = waiting.asks;
    doc["askReviews"] = askReviews;
    doc["grinder"]["step"] = grinderSettings.step;
    doc["grinder"]["lowerIsFiner"] = grinderSettings.lowerIsFiner;
    return fs != nullptr && fs_util::writeJson(*fs, dir + STATE_FILE, doc);
}

uint32_t BeanBook::nextRev(Bean &bean, BeanDrink &drink) { return drink.rev = ++bean.lastRev; }

// The other drinks that use the bag's grind get a new revision too: their earlier shots were ground differently.
void BeanBook::setGrind(Bean &bean, BeanDrink &drink, float grind) {
    if (drink.grind > 0) {
        drink.grind = grind;
        return;
    }
    bean.grind = grind;
    for (auto &other : bean.drinks) {
        if (&other != &drink && other.grind <= 0) {
            nextRev(bean, other);
            other.advice.active = false;
        }
    }
}

void BeanBook::setValue(Bean &bean, BeanDrink &drink, Step step, const learning::Values &values) {
    if (learning::isGrind(step))
        setGrind(bean, drink, values.grind);
    else if (step == Step::WARMER || step == Step::COOLER)
        drink.temperature = values.temperature;
    else
        drink.yield = values.yield;
}

void BeanBook::remember(BeanDrink &drink, const BeanChange &change) {
    drink.log.insert(drink.log.begin(), change);
    if (drink.log.size() > MAX_BEAN_LOG)
        drink.log.resize(MAX_BEAN_LOG);
}

void BeanBook::changedByHand(Bean &bean, BeanDrink &drink) {
    nextRev(bean, drink);
    drink.start = drink.temperature;
    drink.failed = 0;
    drink.settled = 0;
    drink.advice.active = false;
}

const char *BeanBook::save(JsonObjectConst obj, Bean &stored) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    Bean wanted;
    if (!parseBean(obj, wanted))
        return "Invalid beans";
    const Bean *known = wanted.id.isEmpty() ? nullptr : bean(wanted.id);
    if (known == nullptr) {
        if (!wanted.id.isEmpty())
            return "Beans not found";
        if (beans.size() >= MAX_BEANS)
            return "Too many bags";
        wanted.id = generateShortID();
        wanted.lastRev = 0;
    } else if (wanted.lastRev != known->lastRev) {
        return "Changed in the meantime"; // a review changed it while it was being edited
    }
    const bool newGrind = known != nullptr && !same(known->grind, wanted.grind);
    for (auto &drink : wanted.drinks) {
        // What the machine learned is not the client's to change.
        const BeanDrink *before = nullptr;
        if (known != nullptr) {
            for (const auto &candidate : known->drinks) {
                if (candidate.id == drink.id)
                    before = &candidate;
            }
        }
        if (before == nullptr) {
            drink.log.clear();
            changedByHand(wanted, drink);
            continue;
        }
        drink.start = before->start;
        drink.rev = before->rev;
        drink.failed = before->failed;
        drink.settled = before->settled;
        drink.advice = before->advice;
        drink.log = before->log;
        if (before->profileId != drink.profileId || !same(before->temperature, drink.temperature) ||
            !same(before->dose, drink.dose) || !same(before->yield, drink.yield) || !same(before->grind, drink.grind) ||
            !same(before->time, drink.time) || (newGrind && drink.grind <= 0))
            changedByHand(wanted, drink);
    }
    if (!store(wanted))
        return "Save failed";
    if (selected.bean == wanted.id && (wanted.archived || wanted.drink(selected.drink) == nullptr)) {
        selected = {};
        storeState();
    }
    stored = wanted;
    return nullptr;
}

bool BeanBook::remove(const String &beanId) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    const Bean *known = bean(beanId);
    if (known == nullptr || !fs->remove(dir + "/" + known->id + ".json"))
        return false;
    beans.erase(beans.begin() + (known - beans.data()));
    if (selected.bean == beanId)
        selected = {};
    if (waiting.recipe.bean == beanId)
        waiting = {};
    storeState();
    return true;
}

bool BeanBook::select(const Selection &recipe) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if (!recipe.bean.isEmpty() && !usable(recipe))
        return false;
    if (selected == recipe)
        return true;
    selected = recipe.bean.isEmpty() ? Selection{} : recipe;
    if (!selected.bean.isEmpty())
        lastSelected = selected;
    storeState();
    return true;
}

bool BeanBook::setGrinder(const learning::Grinder &grinder) {
    if (!std::isfinite(grinder.step) || grinder.step < 0.01f || grinder.step > 100)
        return false;
    std::lock_guard<std::recursive_mutex> guard(mutex);
    grinderSettings = grinder;
    return storeState();
}

bool BeanBook::adjust(const Selection &recipe, float temperature, float dose, float yield, float time) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    Bean *known = bean(recipe.bean);
    if (known == nullptr || known->drink(recipe.drink) == nullptr)
        return false;
    Bean changed = *known;
    BeanDrink &drink = *changed.drink(recipe.drink);
    if (same(drink.temperature, temperature) && same(drink.dose, dose) && same(drink.yield, yield) && same(drink.time, time))
        return true;
    drink.temperature = temperature;
    drink.dose = dose;
    drink.yield = yield;
    drink.time = time;
    changedByHand(changed, drink);
    return store(changed);
}

bool BeanBook::setAsksReviews(bool ask) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    askReviews = ask;
    if (!ask)
        waiting.asks = MAX_REVIEW_ASKS;
    return storeState();
}

void BeanBook::shotSaved(uint32_t shot, const Selection &recipe) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    waiting = Pending{shot, recipe, askReviews ? uint8_t{0} : MAX_REVIEW_ASKS};
    storeState();
}

void BeanBook::askedForReview() {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if (waiting.shot == NO_SHOT || waiting.asks >= MAX_REVIEW_ASKS)
        return;
    waiting.asks++;
    storeState();
}

void BeanBook::forgetReview(uint32_t shot) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    if (waiting.shot == NO_SHOT || waiting.shot != shot)
        return;
    waiting = {};
    storeState();
}

BeanBook::Result BeanBook::review(const Review &review) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    Result result;
    Bean *known = bean(review.recipe.bean);
    if (known == nullptr || known->drink(review.recipe.drink) == nullptr)
        return result;
    result.found = true;
    Bean changed = *known;
    BeanDrink &drink = *changed.drink(review.recipe.drink);
    result.before = result.after = changed.values(drink);
    if (review.rev != drink.rev) {
        result.outdated = true;
        return result;
    }

    learning::Input input;
    input.taste = review.taste;
    input.strength = review.strength;
    input.shot = review.facts;
    input.values = result.before;
    input.dose = drink.dose;
    input.start = drink.start;
    input.failed = drink.failed;
    input.grinder = grinderSettings;
    // A copy: remember() below moves the entries.
    const bool hasPrevious = !drink.log.empty() && drink.log[0].revAfter == drink.rev && !drink.log[0].revert;
    const BeanChange previous = hasPrevious ? drink.log[0] : BeanChange{};
    if (hasPrevious)
        input.previous = {previous.step, amountOf(previous), learning::problems(previous.taste, previous.strength),
                          previous.provenBy != NO_SHOT && previous.provenBy != review.shot};

    const learning::Decision decision = learning::decide(input);
    result.outcome = decision.outcome;
    result.step = decision.step;

    BeanChange change;
    change.step = decision.step;
    change.before = result.before;
    change.after = decision.values;
    change.taste = review.taste;
    change.strength = review.strength;
    change.shot = review.shot;
    change.time = review.time;
    change.revBefore = drink.rev;
    change.failedBefore = drink.failed;

    if (decision.outcome == Outcome::TOO_COLD || decision.outcome == Outcome::TOO_SHORT)
        return result;
    const bool proves = hasPrevious && previous.provenBy == NO_SHOT && decision.outcome != Outcome::REVERT;
    if (proves)
        drink.log[0].provenBy = review.shot;
    const bool wasSettled = drink.isSettled();
    drink.settled = decision.outcome == Outcome::KEEP ? drink.rev : 0;

    switch (decision.outcome) {
    case Outcome::KEEP:
        if (!proves && wasSettled && drink.failed == 0 && !drink.advice.active)
            return result;
        drink.failed = 0;
        drink.advice.active = false;
        break;
    case Outcome::REVERT:
        drink.failed |= learning::mask(previous.step);
        change.revert = true;
        change.after = result.before;
        if (learning::isGrind(previous.step))
            change.after.grind = previous.before.grind;
        else if (previous.step == Step::WARMER || previous.step == Step::COOLER)
            change.after.temperature = previous.before.temperature;
        else
            change.after.yield = previous.before.yield;
        [[fallthrough]];
    case Outcome::ADJUST:
        result.after = change.after;
        if (learning::isGrind(decision.step)) {
            drink.advice.active = true; // counts once the grinder is set
            drink.advice.change = change;
        } else {
            drink.advice.active = false;
            setValue(changed, drink, decision.step, change.after);
            change.revAfter = nextRev(changed, drink);
            remember(drink, change);
        }
        break;
    default:
        if (!proves && !wasSettled)
            return result;
    }
    if (!store(changed)) {
        result.failed = true;
        result.outcome = Outcome::KEEP;
        result.step = Step::NONE;
        result.after = result.before;
    }
    return result;
}

bool BeanBook::undo(const Selection &recipe, uint32_t &shot) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    Bean *known = bean(recipe.bean);
    if (known == nullptr || known->drink(recipe.drink) == nullptr)
        return false;
    Bean changed = *known;
    BeanDrink &drink = *changed.drink(recipe.drink);
    if (drink.advice.active) {
        drink.advice.active = false;
        drink.failed = drink.advice.change.failedBefore;
        shot = drink.advice.change.shot;
        return store(changed);
    }
    if (drink.log.empty() || drink.log[0].revAfter != drink.rev)
        return false; // changed by hand since then
    const BeanChange change = drink.log[0];
    setValue(changed, drink, change.step, change.before);
    drink.rev = change.revBefore; // the same recipe again, so its shots count again
    changed.lastRev++;            // but a page that still shows the undone one is out of date
    drink.failed = change.failedBefore;
    drink.log.erase(drink.log.begin());
    shot = change.shot;
    return store(changed);
}

bool BeanBook::grindDone(const Selection &recipe) {
    std::lock_guard<std::recursive_mutex> guard(mutex);
    Bean *known = bean(recipe.bean);
    if (known == nullptr || known->drink(recipe.drink) == nullptr || !known->drink(recipe.drink)->advice.active)
        return false;
    Bean changed = *known;
    BeanDrink &drink = *changed.drink(recipe.drink);
    BeanChange change = drink.advice.change;
    drink.advice.active = false;
    setValue(changed, drink, change.step, change.after);
    change.revAfter = nextRev(changed, drink);
    remember(drink, change);
    return store(changed);
}
