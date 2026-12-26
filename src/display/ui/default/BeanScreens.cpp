#include "BeanScreens.h"

#include <display/core/Controller.h>
#include <display/core/process/BrewProcess.h>
#include <display/ui/default/eez/images.h>
#include <display/ui/default/eez/ui.h>
#include <display/ui/utils/ascii_text.h>

using learning::Outcome;
using learning::Step;
using learning::Strength;
using learning::Taste;

namespace {
constexpr uint32_t IGNORE_TAPS_MS = 400; // the finger was aimed at what was there before
constexpr uint32_t PROMPT_CHECK_MS = 500;
constexpr const char *DOT = " \xE2\x80\xA2 "; // the only separator in the font

const uint32_t *colors() { return theme_colors[eez_flow_get_selected_theme_index()]; }

String number(float value) {
    String result(value, 2);
    while (result.endsWith("0"))
        result.remove(result.length() - 1);
    if (result.endsWith("."))
        result.remove(result.length() - 1);
    return result;
}

String recipeText(const Bean &bean, const BeanDrink &drink) {
    String result;
    const auto add = [&](const String &part) {
        if (!result.isEmpty())
            result += DOT;
        result += part;
    };
    if (bean.grindOf(drink) > 0)
        add("Grind " + number(bean.grindOf(drink)));
    if (drink.dose > 0)
        add(number(drink.dose) + " g in");
    if (drink.yield > 0)
        add(number(drink.yield) + " g out");
    return result;
}

String reviewText(Taste taste, Strength strength) {
    const char *first = taste == Taste::SOUR ? "sour" : taste == Taste::BITTER ? "bitter" : nullptr;
    const char *second = strength == Strength::WEAK ? "weak" : strength == Strength::STRONG ? "strong" : nullptr;
    if (first != nullptr && second != nullptr)
        return String(first) + " and " + second;
    return first != nullptr ? first : second != nullptr ? second : "good";
}

String beanLabel(const Bean &bean) { return asciiName(bean.name, "Beans"); }

String drinkLabel(const Bean &bean, const BeanDrink &drink) {
    size_t number = 1;
    for (; number < bean.drinks.size() && bean.drinks[number - 1].id != drink.id; number++) {
    }
    return asciiName(drink.name, "Drink " + String(number));
}

void setHidden(lv_obj_t *obj, bool hidden) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) != hidden)
        (hidden ? lv_obj_add_flag : lv_obj_clear_flag)(obj, LV_OBJ_FLAG_HIDDEN);
}

void setText(lv_obj_t *label, const String &value) {
    if (strcmp(lv_label_get_text(label), value.c_str()) != 0)
        lv_label_set_text(label, value.c_str());
}
} // namespace

const char *BeanScreens::beanName() const {
    if (current.name.isEmpty() || ProfileManager::isSystemProfile(controller->getSettings().getSelectedProfile()))
        return nullptr;
    return current.name.c_str();
}

bool BeanScreens::update(bool ready) {
    if (objects.brew_screen == nullptr)
        return false;
    if (host != objects.brew_screen) { // the old screen took everything on it along
        host = objects.brew_screen;
        cover = recipeLabel = modeSwitch = nullptr;
    }
    const bool changed = seenVersion != Beans.getBook().version();
    if (changed)
        refresh();
    updateBrewLabels();
    updateSwitch();

    if (!ready) {
        queued = NOTHING; // tapped just before a brew started: too late
        if (isOpen())
            close();
        return changed;
    }
    if (queued != NOTHING) {
        const uint8_t action = queued;
        queued = NOTHING;
        handle(action);
    }
    const uint32_t now = lv_tick_get();
    if (!isOpen() && now - lastPromptCheck >= PROMPT_CHECK_MS) {
        lastPromptCheck = now;
        const auto prompt = Beans.nextPrompt();
        if (prompt == BeansPlugin::Prompt::REVIEW) {
            startReview();
        } else if (prompt == BeansPlugin::Prompt::GRIND) {
            recipe = Beans.getBook().active();
            open(View::GRIND);
        }
    }
    if (isOpen() && theme != eez_flow_get_selected_theme_index())
        redraw = true;
    if (redraw)
        draw();
    return changed;
}

void BeanScreens::startReview() {
    reviewing = Beans.getBook().pending();
    recipe = reviewing.recipe;
    taste = strength = -1;
    Beans.getBook().askedForReview();
    open(View::REVIEW);
}

bool BeanScreens::waitsForReview(const BeanBook::Selection &wanted) const {
    const BeanBook::Pending pending = Beans.getBook().pending();
    return pending.shot != NO_SHOT && pending.recipe == wanted;
}

// The book changed, here or on the web page.
void BeanScreens::refresh() {
    const BeanBook &book = Beans.getBook();
    seenVersion = book.version();
    current = {};
    const std::vector<Bean> all = book.list();
    hasBags = std::any_of(all.begin(), all.end(), [](const Bean &candidate) { return !candidate.archived; });
    Bean bean;
    BeanDrink drink;
    if (book.find(book.active(), bean, drink))
        current = {beanLabel(bean), drinkLabel(bean, drink), recipeText(bean, drink), drink.profileId, drink.yield};

    if (view == View::PICKER) {
        const String shown = page < bags.size() ? bags[page].id : String();
        openPicker();
        for (size_t i = 0; i < bags.size(); i++) {
            if (bags[i].id == shown)
                page = i;
        }
    } else if (view == View::REVIEW && book.pending().shot != reviewing.shot) {
        close(); // reviewed on the web page
    } else if (view == View::GRIND && (!book.find(recipe, bean, drink) || !drink.advice.active)) {
        close();
    } else if (view == View::MESSAGE) {
        canUndo = false; // whatever happened, the newest change may be another one now
        redraw = true;
    }
}

// The labels are made by EEZ Studio; without beans they show the profile as always.
void BeanScreens::updateBrewLabels() {
    if (objects.profile_info == nullptr || objects.obj6 == nullptr || objects.profile_select_button == nullptr)
        return;
    const bool beans = beanName() != nullptr;
    if (recipeLabel == nullptr) {
        if (!beans)
            return;
        recipeLabel = lv_label_create(objects.profile_info);
        lv_obj_set_style_text_font(recipeLabel, &lv_font_montserrat_18, 0);
    }
    const lv_color_t color = lv_color_hex(colors()[0]);
    if (lv_obj_get_style_text_color(recipeLabel, LV_PART_MAIN).full != color.full)
        lv_obj_set_style_text_color(recipeLabel, color, 0);
    setText(objects.obj6, beans ? current.drink : String("Selected profile"));
    setText(recipeLabel, current.recipe);
    setHidden(recipeLabel, !beans);
    const lv_img_dsc_t *icon = beans ? &img_coffee_beans_three_40x40 : &img_dropdown_bar_40x40;
    if (lv_imgbtn_get_src_middle(objects.profile_select_button, LV_IMGBTN_STATE_RELEASED) != icon)
        lv_imgbtn_set_src(objects.profile_select_button, LV_IMGBTN_STATE_RELEASED, nullptr, icon, nullptr);
}

// Takes the place of the title "Brew" when there is something to choose. It hangs next to that title, so the settings and
// the confirmation behave as always.
void BeanScreens::updateSwitch() {
    if (objects.obj5 == nullptr || objects.adjustments == nullptr)
        return;
    const bool shown = hasBags && lv_obj_has_flag(objects.adjustments, LV_OBJ_FLAG_HIDDEN);
    if (modeSwitch == nullptr) {
        if (!shown)
            return;
        modeSwitch = lv_obj_create(lv_obj_get_parent(objects.obj5));
        lv_obj_remove_style_all(modeSwitch);
        lv_obj_set_size(modeSwitch, 200, 46);
        lv_obj_align(modeSwitch, LV_ALIGN_CENTER, 0, -140);
        lv_obj_set_style_radius(modeSwitch, 23, 0);
        lv_obj_set_style_border_width(modeSwitch, 2, 0);
        lv_obj_set_style_border_opa(modeSwitch, LV_OPA_40, 0);
        lv_obj_clear_flag(modeSwitch, LV_OBJ_FLAG_SCROLLABLE);
        switchLook = -1;
    }
    setHidden(modeSwitch, !shown);
    setHidden(objects.obj5, shown);
    const bool beans = beanName() != nullptr;
    const int look = eez_flow_get_selected_theme_index() * 2 + (beans ? 1 : 0);
    if (!shown || look == switchLook)
        return;
    switchLook = look;
    lv_obj_set_style_border_color(modeSwitch, lv_color_hex(colors()[0]), 0);
    lv_obj_clean(modeSwitch);
    for (const bool side : {false, true}) {
        const bool chosen = side == beans;
        lv_obj_t *half =
            button(modeSwitch, side ? "Beans" : "Profile", side ? TO_BEANS : TO_PROFILE, side ? 49 : -49, 0, 98, 42, chosen);
        lv_obj_set_style_border_width(half, 0, 0);
        lv_obj_set_ext_click_area(half, 8);
        if (chosen)
            lv_obj_clear_flag(half, LV_OBJ_FLAG_CLICKABLE);
    }
}

// Without a scale only a person can stop the shot at the right weight.
void BeanScreens::updateStopHint(bool chartMode) {
    if (objects.status_screen == nullptr)
        return;
    if (stopHost != objects.status_screen) {
        stopHost = objects.status_screen;
        stopHint = nullptr;
    }
    bool shown = false;
    if (beanName() != nullptr && current.yield > 0) {
        std::lock_guard<std::recursive_mutex> guard(controller->getProcessLock());
        Process *process = controller->getProcess();
        if (process != nullptr && process->getType() == MODE_BREW && process->isActive()) {
            const auto *brew = static_cast<BrewProcess *>(process);
            shown = brew->target == ProcessTarget::TIME && brew->profile.id == current.profileId;
        }
    }
    if (stopHint == nullptr) {
        if (!shown)
            return;
        stopHint = lv_label_create(stopHost);
        lv_obj_set_style_text_font(stopHint, &lv_font_montserrat_20, 0);
    }
    setHidden(stopHint, !shown);
    setHidden(objects.step_label, shown); // the hint takes the place of "BREW"
    if (!shown)
        return;
    lv_obj_set_style_text_color(stopHint, lv_color_hex(colors()[0]), 0);
    setText(stopHint, "Stop at about " + String(lroundf(current.yield)) + " g");
    lv_obj_align(stopHint, LV_ALIGN_CENTER, 0, chartMode ? 112 : -70);
}

bool BeanScreens::openPicker() {
    const BeanBook &book = Beans.getBook();
    const BeanBook::Selection active = book.active();
    bags.clear();
    for (auto &bean : book.list()) {
        if (!bean.archived)
            bags.push_back(std::move(bean));
    }
    if (bags.empty()) {
        close();
        return false;
    }
    page = drinkIndex = 0;
    for (size_t i = 0; i < bags.size(); i++) {
        if (bags[i].id != active.bean)
            continue;
        page = i;
        for (size_t j = 0; j < bags[i].drinks.size(); j++) {
            if (bags[i].drinks[j].id == active.drink)
                drinkIndex = j;
        }
    }
    open(View::PICKER);
    return true;
}

void BeanScreens::open(View next) {
    if (view != next)
        openedAt = lv_tick_get();
    view = next;
    redraw = true;
}

void BeanScreens::close() {
    // Leaving a question open is "later" too: no asking again each time the Brew screen comes back.
    if (view == View::REVIEW)
        Beans.snooze(BeansPlugin::Prompt::REVIEW);
    else if (view == View::GRIND)
        Beans.snooze(BeansPlugin::Prompt::GRIND);
    view = View::NONE;
    redraw = false;
    queued = NOTHING;
    bags.clear();
    if (cover != nullptr) {
        lv_obj_del(cover);
        cover = nullptr;
    }
}

void BeanScreens::handle(uint8_t action) {
    if (action >= DRINK) {
        drinkIndex = action - DRINK;
        redraw = true;
    } else if (action >= TASTE) {
        if (action >= STRENGTH)
            strength = action - STRENGTH;
        else
            taste = action - TASTE;
        redraw = true;
        if (taste >= 0 && strength >= 0) {
            const auto reviewed = Beans.review(reviewing.shot, static_cast<Taste>(taste), static_cast<Strength>(strength));
            showResult(reviewed);
        }
    } else if (action == PREVIOUS || action == NEXT) {
        page = (page + (action == NEXT ? 1 : bags.size() - 1)) % bags.size();
        drinkIndex = 0;
        redraw = true;
    } else if (action == USE) {
        if (drinkIndex < bags[page].drinks.size()) {
            const BeanBook::Selection chosen{bags[page].id, bags[page].drinks[drinkIndex].id};
            if (Beans.select(chosen))
                close();
            else
                redraw = true; // its profile was deleted just now; the picker tells so
        }
    } else if (action == REVIEW_SHOT) {
        if (Beans.getBook().pending().shot != NO_SHOT) // reviewed on the web page just now
            startReview();
        else
            redraw = true;
    } else if (action == TO_PROFILE) {
        Beans.select({});
    } else if (action == TO_BEANS) {
        if (!Beans.selectRecent())
            openPicker(); // which one?
    } else if (action == DONE) {
        view = View::NONE; // not "later"
        Beans.grindDone(recipe);
        close();
    } else if (action == UNDO) {
        Beans.undo(recipe);
        close();
    } else {
        close();
    }
}

void BeanScreens::showResult(const BeansPlugin::Reviewed &reviewed) {
    const BeanBook::Result &result = reviewed.result;
    view = View::NONE; // it is answered, so do not snooze
    if (reviewed.error == nullptr && result.found && !result.outdated && learning::isGrind(result.step) &&
        recipe == Beans.getBook().active()) {
        open(View::GRIND);
        return;
    }
    seenVersion = Beans.getBook().version(); // this change is the one shown here
    canUndo = false;
    detail = "";
    if (reviewed.error != nullptr) {
        headline = "Could not save it";
        detail = reviewed.error;
    } else if (!result.found || result.outdated) {
        headline = "Saved";
        detail = result.found ? "The recipe changed after this shot, so nothing changes now" : "These beans are gone";
    } else {
        const auto instead = [&](float now, float before, const char *unit) {
            detail = number(now) + unit + " instead of " + number(before) + unit;
        };
        switch (result.outcome) {
        case Outcome::KEEP:
            headline = "Keep it like this";
            detail = Beans.getBook().asksReviews() ? "No more questions until the recipe changes" : "Nothing changes";
            break;
        case Outcome::CHECK_PUCK:
            headline = "Check the coffee bed";
            detail = "Bitter and weak: water found an easy way through. Spread and tamp evenly. Nothing changes";
            break;
        case Outcome::STUCK:
            headline = "No more small steps";
            detail = "Another profile may suit these beans better";
            break;
        case Outcome::TOO_COLD:
            headline = "The machine was too cold";
            detail = "Nothing changes. Give it more time to warm up";
            break;
        case Outcome::TOO_SHORT:
            headline = "The shot was too short";
            detail = "Nothing changes";
            break;
        default: {
            canUndo = true;
            const float heat = result.after.temperature - result.before.temperature;
            const float weight = result.after.yield - result.before.yield;
            if (learning::isGrind(result.step)) {
                headline = result.step == Step::FINER ? "Grind a bit finer" : "Grind a bit coarser";
                if (result.after.grind > 0)
                    instead(result.after.grind, result.before.grind, "");
            } else if (std::fabs(weight) > 0.01f) {
                headline = number(std::fabs(weight)) + (weight > 0 ? " g more in the cup" : " g less in the cup");
                instead(result.after.yield, result.before.yield, " g");
            } else {
                headline = number(std::fabs(heat)) + (heat > 0 ? "\xC2\xB0"
                                                                 "C warmer"
                                                               : "\xC2\xB0"
                                                                 "C cooler");
                const Profile &profile = controller->getProfileManager()->getSelectedProfile();
                if (recipe == Beans.getBook().active() && profile.id == current.profileId)
                    instead(profile.temperature, profile.temperature - heat,
                            "\xC2\xB0"
                            "C");
            }
        }
        }
    }
    open(View::MESSAGE);
}

lv_obj_t *BeanScreens::text(const String &value, const lv_font_t *font, lv_coord_t y, bool quiet, lv_coord_t width) {
    lv_obj_t *label = lv_label_create(cover);
    lv_label_set_text(label, value.c_str());
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(colors()[0]), 0);
    lv_obj_set_style_text_opa(label, quiet ? LV_OPA_80 : LV_OPA_COVER, 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    return label;
}

void BeanScreens::title(const String &value) {
    lv_obj_set_style_text_color(text(value, &lv_font_montserrat_20, -178, false, 200), lv_color_hex(colors()[7]), 0);
}

lv_obj_t *BeanScreens::button(lv_obj_t *parent, const String &value, uint8_t action, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                              lv_coord_t height, bool filled) {
    const lv_color_t front = lv_color_hex(colors()[0]);
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, width, height);
    lv_obj_align(obj, LV_ALIGN_CENTER, x, y);
    lv_obj_set_style_radius(obj, 20, 0);
    lv_obj_set_style_bg_color(obj, front, 0);
    lv_obj_set_style_bg_opa(obj, filled ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(obj, filled ? LV_OPA_80 : LV_OPA_30, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(obj, front, 0);
    lv_obj_set_style_border_opa(obj, LV_OPA_40, 0);
    lv_obj_set_style_border_width(obj, filled ? 0 : 2, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(obj, reinterpret_cast<void *>(static_cast<uintptr_t>(action)));
    lv_obj_add_event_cb(obj, onClick, LV_EVENT_SHORT_CLICKED, this);

    lv_obj_t *label = lv_label_create(obj);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_label_set_text(label, value.c_str());
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(colors()[filled ? 1 : 0]), 0);
    lv_obj_set_size(label, width - 12, lv_font_montserrat_20.line_height);
    lv_obj_center(label);
    return obj;
}

lv_obj_t *BeanScreens::symbol(const char *value, uint8_t action, lv_coord_t x, lv_coord_t y) {
    lv_obj_t *obj = button(cover, value, action, x, y, 60, 56, false);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_text_font(lv_obj_get_child(obj, 0), &lv_font_montserrat_24, 0);
    lv_obj_set_height(lv_obj_get_child(obj, 0), lv_font_montserrat_24.line_height);
    return obj;
}

void BeanScreens::draw() {
    redraw = false;
    theme = eez_flow_get_selected_theme_index();
    if (cover == nullptr) {
        cover = lv_obj_create(host);
        lv_obj_remove_style_all(cover);
        lv_obj_set_size(cover, LV_PCT(100), LV_PCT(100));
        lv_obj_center(cover);
        lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
        lv_obj_clear_flag(cover, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_clear_flag(cover, LV_OBJ_FLAG_GESTURE_BUBBLE); // a swipe on the Brew screen opens the menu
        lv_obj_add_event_cb(cover, onGesture, LV_EVENT_GESTURE, this);
    }
    lv_obj_clean(cover);
    lv_obj_set_style_bg_color(cover, lv_color_hex(colors()[1]), 0);
    if (view == View::PICKER)
        drawPicker();
    else if (view == View::REVIEW)
        drawReview();
    else if (view == View::GRIND)
        drawGrind();
    else
        drawMessage();
}

void BeanScreens::drawPicker() {
    if (bags.size() > 1) {
        title("Beans " + String(page + 1) + "/" + String(bags.size()));
        symbol(LV_SYMBOL_LEFT, PREVIOUS, -200, 0);
        symbol(LV_SYMBOL_RIGHT, NEXT, 200, 0);
    } else {
        title("Beans");
    }
    symbol(LV_SYMBOL_CLOSE, CLOSE, 0, 196);
    const Bean &bean = bags[page];
    lv_obj_t *name = text(beanLabel(bean), &lv_font_montserrat_24, -134, false, 330);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_height(name, lv_font_montserrat_24.line_height);
    text(bean.roast == "light"  ? "Light roast"
         : bean.roast == "dark" ? "Dark roast"
                                : "Medium roast",
         &lv_font_montserrat_18, -102, true);

    drinkIndex = std::min(drinkIndex, bean.drinks.size() - 1);
    const bool twoRows = bean.drinks.size() > 2;
    for (size_t i = 0; i < bean.drinks.size(); i++) {
        const bool alone = i % 2 == 0 && i + 1 == bean.drinks.size();
        button(cover, drinkLabel(bean, bean.drinks[i]), DRINK + i,
               alone        ? 0
               : i % 2 == 0 ? -78
                            : 78,
               !twoRows ? -42
               : i < 2  ? -60
                        : -8,
               148, twoRows ? 46 : 68, i == drinkIndex);
    }

    const BeanDrink &drink = bean.drinks[drinkIndex];
    Profile profile;
    if (!controller->getProfileManager()->loadProfile(drink.profileId, profile)) {
        text("Its profile is gone. Choose another one on the web page", &lv_font_montserrat_18, 60, true, 300);
        return;
    }
    applyRecipe(drink, profile);
    lv_obj_t *line = text(asciiText(profile.label) + DOT + number(profile.temperature) +
                              "\xC2\xB0"
                              "C",
                          &lv_font_montserrat_18, 36, false, 330);
    lv_label_set_long_mode(line, LV_LABEL_LONG_DOT);
    lv_obj_set_height(line, lv_font_montserrat_18.line_height);
    text(recipeText(bean, drink), &lv_font_montserrat_18, 64, true);
    if (waitsForReview({bean.id, drink.id})) {
        button(cover, "Review shot", REVIEW_SHOT, -82, 126, 152, 64, false);
        button(cover, "Use this", USE, 82, 126, 152, 64, true);
    } else {
        button(cover, "Use this", USE, 0, 126, 172, 64, true);
    }
}

void BeanScreens::drawReview() {
    Bean bean;
    BeanDrink drink;
    text("How was it?", &lv_font_montserrat_24, -178);
    if (Beans.getBook().find(recipe, bean, drink)) {
        lv_obj_t *name = text(beanLabel(bean) + DOT + drinkLabel(bean, drink), &lv_font_montserrat_18, -146, true, 300);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_height(name, lv_font_montserrat_18.line_height);
    }
    static const char *const TASTES[] = {"Sour", "Good", "Bitter"};
    static const char *const STRENGTHS[] = {"Weak", "Good", "Strong"};
    text("Taste", &lv_font_montserrat_18, -108, true);
    text("Strength", &lv_font_montserrat_18, 16, true);
    for (int i = 0; i < 3; i++) {
        button(cover, TASTES[i], TASTE + i, (i - 1) * 134, -52, 126, 76, taste == i);
        button(cover, STRENGTHS[i], STRENGTH + i, (i - 1) * 134, 72, 126, 76, strength == i);
    }
    button(cover, "Later", LATER, 0, 166, 150, 60, false);
}

void BeanScreens::drawGrind() {
    Bean bean;
    BeanDrink drink;
    if (!Beans.getBook().find(recipe, bean, drink)) {
        close();
        return;
    }
    const BeanChange &change = drink.advice.change;
    title("Before the next shot");
    text(change.step == Step::FINER ? "Grind a bit finer" : "Grind a bit coarser", &lv_font_montserrat_24, -110);
    if (change.after.grind > 0)
        text(number(change.before.grind) + "  " LV_SYMBOL_RIGHT "  " + number(change.after.grind), &lv_font_montserrat_34, -36);
    text("The last shot was " + reviewText(change.taste, change.strength), &lv_font_montserrat_18, 26, true);
    button(cover, "Later", LATER, -82, 104, 152, 70, false);
    button(cover, "Done", DONE, 82, 104, 152, 70, true);
}

void BeanScreens::drawMessage() {
    title("Next time");
    text(headline, &lv_font_montserrat_24, -84);
    text(detail, &lv_font_montserrat_18, -10, true, 320);
    if (canUndo) {
        button(cover, "Undo", UNDO, -82, 104, 152, 70, false);
        button(cover, "OK", CLOSE, 82, 104, 152, 70, true);
    } else {
        button(cover, "OK", CLOSE, 0, 104, 152, 70, true);
    }
}

void BeanScreens::onClick(lv_event_t *e) {
    auto *screens = static_cast<BeanScreens *>(lv_event_get_user_data(e));
    if (lv_tick_elaps(screens->openedAt) >= IGNORE_TAPS_MS)
        screens->queued = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_obj_get_user_data(lv_event_get_current_target(e))));
}

void BeanScreens::onGesture(lv_event_t *e) {
    auto *screens = static_cast<BeanScreens *>(lv_event_get_user_data(e));
    const lv_dir_t direction = lv_indev_get_gesture_dir(lv_indev_get_act());
    if (screens->view != View::PICKER || (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT))
        return;
    lv_indev_wait_release(lv_indev_get_act()); // the swipe is not also a tap
    screens->queued = direction == LV_DIR_LEFT ? NEXT : PREVIOUS;
}
