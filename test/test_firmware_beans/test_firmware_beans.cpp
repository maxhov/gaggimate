// The bags of beans: what is stored, what a review changes, and that everything can be taken back.

#include <unity.h>

#include "FakeBoard.h"

#include <LittleFS.h>
#include <filesystem>
#include <fs_shim.cpp>

#include <display/core/BeanBook.cpp>
#include <display/ui/utils/ascii_text.h>
#include <display/util/FsUtil.cpp>

using learning::Outcome;
using learning::Step;
using learning::Strength;
using learning::Taste;

static int nextId;
static uint32_t nextShot; // set in a test with several shots with one recipe; 0 = the number follows from the recipe
String generateShortID(uint8_t) { return "bag" + String(++nextId); }

static const char *const PERU = R"({"name":" Peru ","roast":"medium","grind":4.6,"drinks":[
    {"id":"espresso","name":"Espresso","profileId":"lmleva","temperature":3,"dose":18,"yield":36},
    {"id":"cappuccino","name":"Cappuccino","profileId":"9bar","temperature":0,"dose":18,"yield":30}]})";

static BeanBook *book;
static const BeanBook::Selection ESPRESSO{"bag1", "espresso"};
static const BeanBook::Selection CAPPUCCINO{"bag1", "cappuccino"};

static void restart() {
    delete book;
    book = new BeanBook();
    book->begin(&LittleFS, "/b");
}

void setUp() {
    nextId = 0;
    nextShot = 0;
    std::filesystem::remove_all("sim_data"); // in the temp folder from main()
    LittleFS.begin();
    restart();
}
void tearDown() {}

static const char *save(const String &json, Bean *stored = nullptr) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    Bean bean;
    const char *error = book->save(doc.as<JsonObjectConst>(), bean);
    if (stored != nullptr)
        *stored = bean;
    return error;
}

static Bean bean(const BeanBook::Selection &recipe = ESPRESSO) {
    Bean found;
    BeanDrink drink;
    TEST_ASSERT_TRUE(book->find(recipe, found, drink));
    return found;
}
static BeanDrink drink(const BeanBook::Selection &recipe = ESPRESSO) {
    Bean found = bean(recipe);
    return *found.drink(recipe.drink);
}

static BeanBook::Result review(Taste taste, Strength strength, uint32_t rev, const BeanBook::Selection &recipe = ESPRESSO) {
    BeanBook::Review shot;
    shot.shot = nextShot > 0 ? nextShot++ : 100 + rev;
    shot.recipe = recipe;
    shot.rev = rev;
    shot.facts.seconds = 30;
    shot.taste = taste;
    shot.strength = strength;
    return book->review(shot);
}
static BeanBook::Result reviewNow(Taste taste, Strength strength, const BeanBook::Selection &recipe = ESPRESSO) {
    return review(taste, strength, drink(recipe).rev, recipe);
}

static void assertOutcome(Outcome expected, const BeanBook::Result &result) {
    TEST_ASSERT_TRUE(result.found);
    TEST_ASSERT_FALSE(result.outdated);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(result.outcome));
}

static Profile profile(const char *json) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    Profile result;
    TEST_ASSERT_TRUE(parseProfile(doc.as<JsonObject>(), result));
    return result;
}

void test_a_bag_survives_a_restart() {
    TEST_ASSERT_NULL(save(PERU));
    TEST_ASSERT_TRUE(book->select(CAPPUCCINO));
    TEST_ASSERT_TRUE(book->setGrinder({1, false}));
    book->shotSaved(0, CAPPUCCINO);
    restart();
    TEST_ASSERT_EQUAL_STRING("Peru", bean().name.c_str());
    TEST_ASSERT_EQUAL_FLOAT(4.6f, bean().grind);
    TEST_ASSERT_EQUAL_STRING("lmleva", drink().profileId.c_str());
    TEST_ASSERT_EQUAL_FLOAT(3, drink().temperature);
    TEST_ASSERT_TRUE(book->active() == CAPPUCCINO);
    TEST_ASSERT_EQUAL_UINT32(0, book->pending().shot);
    TEST_ASSERT_EQUAL_FLOAT(1, book->grinder().step);
    TEST_ASSERT_FALSE(book->grinder().lowerIsFiner);
}

void test_wrong_input_is_refused() {
    TEST_ASSERT_NOT_NULL(save(R"({"name":"","drinks":[]})"));
    TEST_ASSERT_NOT_NULL(save(R"({"name":"Peru","drinks":[]})"));
    TEST_ASSERT_NOT_NULL(save(R"({"name":"Peru","drinks":[{"id":"a","name":"A"}]})"));
    TEST_ASSERT_NOT_NULL(save(R"({"id":"../p/9bar","name":"X","drinks":[{"id":"a","name":"A","profileId":"9bar"}]})"));
    TEST_ASSERT_FALSE(book->select({"nope", "espresso"}));
    TEST_ASSERT_FALSE(book->setGrinder({0, true}));
    TEST_ASSERT_EQUAL(0, book->list().size());
}

void test_a_damaged_file_does_not_hide_the_other_bags() {
    save(PERU);
    File file = LittleFS.open("/b/broken.json", "w");
    file.print("{\"name\":");
    file.close();
    restart();
    TEST_ASSERT_EQUAL(1, book->list().size());
}

void test_there_is_a_limit_to_the_number_of_bags() {
    for (size_t i = 0; i < MAX_BEANS; i++)
        TEST_ASSERT_NULL(save(PERU));
    TEST_ASSERT_NOT_NULL(save(PERU));
}

void test_a_review_changes_the_recipe_and_undo_takes_it_back() {
    save(PERU);
    const uint32_t rev = drink().rev;
    const auto result = reviewNow(Taste::GOOD, Strength::WEAK);
    assertOutcome(Outcome::ADJUST, result);
    TEST_ASSERT_EQUAL_FLOAT(36, result.before.yield);
    TEST_ASSERT_EQUAL_FLOAT(33, result.after.yield);
    restart();
    TEST_ASSERT_EQUAL_FLOAT(33, drink().yield);
    TEST_ASSERT_EQUAL_FLOAT(30, drink(CAPPUCCINO).yield);

    uint32_t shot = 0;
    TEST_ASSERT_TRUE(book->undo(ESPRESSO, shot));
    TEST_ASSERT_EQUAL(100 + rev, shot);
    TEST_ASSERT_EQUAL_FLOAT(36, drink().yield);
    TEST_ASSERT_EQUAL(rev, drink().rev);
    TEST_ASSERT_FALSE(book->undo(ESPRESSO, shot));
}

void test_a_page_from_before_an_undo_cannot_bring_the_change_back() {
    save(PERU);
    reviewNow(Taste::GOOD, Strength::WEAK); // 33 g
    JsonDocument page;
    writeBean(page.to<JsonObject>(), bean());
    uint32_t shot = 0;
    TEST_ASSERT_TRUE(book->undo(ESPRESSO, shot));
    Bean stored;
    TEST_ASSERT_EQUAL_STRING("Changed in the meantime", book->save(page.as<JsonObjectConst>(), stored));
    TEST_ASSERT_EQUAL_FLOAT(36, drink().yield);
}

// Two shots with the same recipe: the first review changes it, the second is about something that is gone.
void test_only_shots_with_the_current_recipe_count() {
    save(PERU);
    const uint32_t rev = drink().rev;
    review(Taste::GOOD, Strength::WEAK, rev);
    TEST_ASSERT_TRUE(review(Taste::GOOD, Strength::WEAK, rev).outdated);
    TEST_ASSERT_EQUAL_FLOAT(33, drink().yield);
    TEST_ASSERT_FALSE(review(Taste::GOOD, Strength::WEAK, 1, {"gone", "espresso"}).found);
}

void test_worse_goes_back_and_tries_something_else() {
    save(PERU);
    reviewNow(Taste::GOOD, Strength::WEAK); // 33 g
    const auto result = reviewNow(Taste::SOUR, Strength::STRONG);
    assertOutcome(Outcome::REVERT, result);
    TEST_ASSERT_EQUAL_FLOAT(36, drink().yield);
    assertOutcome(Outcome::ADJUST, reviewNow(Taste::GOOD, Strength::WEAK));
    TEST_ASSERT_TRUE(drink().advice.active); // less did not work, so now the grinder
    TEST_ASSERT_EQUAL_FLOAT(36, drink().yield);

    reviewNow(Taste::GOOD, Strength::GOOD);
    TEST_ASSERT_FALSE(drink().advice.active);
    TEST_ASSERT_EQUAL(0, drink().failed);
}

void test_one_bad_shot_does_not_take_back_a_change_that_was_good() {
    save(PERU);
    nextShot = 1;
    reviewNow(Taste::GOOD, Strength::WEAK); // 33 g
    reviewNow(Taste::GOOD, Strength::GOOD);
    restart(); // still known tomorrow
    const auto result = reviewNow(Taste::SOUR, Strength::WEAK);
    assertOutcome(Outcome::ADJUST, result);
    TEST_ASSERT_EQUAL_FLOAT(33, drink().yield);
    TEST_ASSERT_EQUAL(0, drink().failed);
}

void test_thinking_again_about_a_shot_does_not_prove_the_change() {
    save(PERU);
    nextShot = 1;
    reviewNow(Taste::GOOD, Strength::WEAK); // 33 g
    reviewNow(Taste::GOOD, Strength::GOOD); // tapped the wrong button
    nextShot = 2;
    assertOutcome(Outcome::REVERT, reviewNow(Taste::SOUR, Strength::WEAK));
    TEST_ASSERT_EQUAL_FLOAT(36, drink().yield);
}

void test_a_review_that_could_not_be_stored_can_be_done_again() {
    save(PERU);
    LittleFS.mkdir("/b/bag1.json.tmp"); // no file can be written there
    const auto result = reviewNow(Taste::GOOD, Strength::WEAK);
    TEST_ASSERT_TRUE(result.failed);
    TEST_ASSERT_EQUAL_FLOAT(36, drink().yield);
    LittleFS.rmdir("/b/bag1.json.tmp");
    assertOutcome(Outcome::ADJUST, reviewNow(Taste::GOOD, Strength::WEAK));
    TEST_ASSERT_EQUAL_FLOAT(33, drink().yield);
}

// On an SD card the old file is removed just before the new one gets its name.
void test_a_save_that_was_cut_off_is_finished_at_the_next_start() {
    save(PERU);
    book->select(CAPPUCCINO);
    LittleFS.rename("/b/bag1.json", "/b/bag1.json.tmp");
    LittleFS.rename("/b/state.json", "/b/state.json.tmp");
    File half = LittleFS.open("/b/half.json.tmp", "w"); // cut off earlier, while writing
    half.print("{\"name\":");
    half.close();
    restart();
    TEST_ASSERT_EQUAL(1, book->list().size());
    TEST_ASSERT_TRUE(book->active() == CAPPUCCINO);
    TEST_ASSERT_TRUE(LittleFS.exists("/b/bag1.json"));

    File old = LittleFS.open("/b/bag1.json.tmp", "w"); // cut off before the old file was removed
    old.print("{}");
    old.close();
    restart();
    TEST_ASSERT_EQUAL_STRING("Peru", bean().name.c_str());
}

void test_grind_advice_counts_after_done() {
    save(PERU);
    const uint32_t cappuccinoRev = drink(CAPPUCCINO).rev;
    const uint32_t rev = drink().rev;
    assertOutcome(Outcome::ADJUST, reviewNow(Taste::SOUR, Strength::WEAK));
    TEST_ASSERT_EQUAL_FLOAT(4.6f, bean().grind);
    TEST_ASSERT_EQUAL(rev, drink().rev);

    restart(); // the advice is still there tomorrow
    TEST_ASSERT_TRUE(book->grindDone(ESPRESSO));
    TEST_ASSERT_EQUAL_FLOAT(4.4f, bean().grind);
    TEST_ASSERT_NOT_EQUAL(rev, drink().rev);
    TEST_ASSERT_NOT_EQUAL(cappuccinoRev, drink(CAPPUCCINO).rev); // the same grinder setting, so also a new recipe
    TEST_ASSERT_FALSE(book->grindDone(ESPRESSO));

    uint32_t shot;
    TEST_ASSERT_TRUE(book->undo(ESPRESSO, shot));
    TEST_ASSERT_EQUAL_FLOAT(4.6f, bean().grind);
}

void test_a_grind_that_made_it_worse_is_advised_back() {
    save(PERU);
    reviewNow(Taste::SOUR, Strength::GOOD); // warmer
    reviewNow(Taste::SOUR, Strength::WEAK); // worse: back
    reviewNow(Taste::SOUR, Strength::GOOD); // finer, because warmer failed
    TEST_ASSERT_TRUE(book->grindDone(ESPRESSO));
    TEST_ASSERT_EQUAL_FLOAT(4.4f, bean().grind);
    const auto result = reviewNow(Taste::BITTER, Strength::STRONG);
    assertOutcome(Outcome::REVERT, result);
    TEST_ASSERT_EQUAL_FLOAT(4.6f, result.after.grind);
    TEST_ASSERT_EQUAL_FLOAT(4.4f, bean().grind);
    TEST_ASSERT_TRUE(book->grindDone(ESPRESSO));
    TEST_ASSERT_EQUAL_FLOAT(4.6f, bean().grind);
}

void test_a_drink_can_have_its_own_grind() {
    save(PERU);
    Bean stored = bean();
    stored.drinks[1].grind = 5;
    JsonDocument doc;
    writeBean(doc.to<JsonObject>(), stored);
    TEST_ASSERT_NULL(book->save(doc.as<JsonObjectConst>(), stored));
    reviewNow(Taste::SOUR, Strength::WEAK, CAPPUCCINO);
    TEST_ASSERT_TRUE(book->grindDone(CAPPUCCINO));
    TEST_ASSERT_EQUAL_FLOAT(4.8f, drink(CAPPUCCINO).grind);
    TEST_ASSERT_EQUAL_FLOAT(4.6f, bean().grind);
}

void test_editing_by_hand_starts_a_new_recipe() {
    save(PERU);
    reviewNow(Taste::GOOD, Strength::WEAK);
    const uint32_t rev = drink().rev;
    TEST_ASSERT_TRUE(book->adjust(ESPRESSO, 5, 18, 33, 0));
    TEST_ASSERT_NOT_EQUAL(rev, drink().rev);
    TEST_ASSERT_EQUAL_FLOAT(5, drink().start);
    uint32_t shot;
    TEST_ASSERT_FALSE(book->undo(ESPRESSO, shot));
}

// The web page was open while a review on the machine changed the recipe.
void test_an_old_page_cannot_overwrite_what_was_learned() {
    Bean stored;
    save(PERU, &stored);
    reviewNow(Taste::GOOD, Strength::WEAK);
    JsonDocument doc;
    writeBean(doc.to<JsonObject>(), stored);
    TEST_ASSERT_NOT_NULL(book->save(doc.as<JsonObjectConst>(), stored));
    TEST_ASSERT_EQUAL_FLOAT(33, drink().yield);
}

void test_renaming_keeps_what_was_learned() {
    save(PERU);
    reviewNow(Taste::GOOD, Strength::WEAK);
    Bean stored = bean();
    const uint32_t rev = drink().rev;
    stored.name = "Peru 2";
    stored.drinks[0].log.clear();
    JsonDocument doc;
    writeBean(doc.to<JsonObject>(), stored);
    TEST_ASSERT_NULL(book->save(doc.as<JsonObjectConst>(), stored));
    TEST_ASSERT_EQUAL(rev, drink().rev);
    TEST_ASSERT_EQUAL(1, drink().log.size());
}

void test_putting_the_bag_away_stops_using_it() {
    save(PERU);
    book->select(ESPRESSO);
    Bean stored = bean();
    stored.archived = true;
    JsonDocument doc;
    writeBean(doc.to<JsonObject>(), stored);
    TEST_ASSERT_NULL(book->save(doc.as<JsonObjectConst>(), stored));
    TEST_ASSERT_TRUE(book->active().bean.isEmpty());
    TEST_ASSERT_FALSE(book->select(ESPRESSO));
    book->shotSaved(5, ESPRESSO);
    TEST_ASSERT_TRUE(book->remove("bag1"));
    TEST_ASSERT_EQUAL_UINT32(NO_SHOT, book->pending().shot);
    restart();
    TEST_ASSERT_EQUAL(0, book->list().size());
}

void test_it_asks_twice_at_most() {
    save(PERU);
    book->shotSaved(5, ESPRESSO);
    for (int i = 0; i < 4; i++)
        book->askedForReview();
    TEST_ASSERT_EQUAL(MAX_REVIEW_ASKS, book->pending().asks);
    book->forgetReview(4);
    TEST_ASSERT_EQUAL(5, book->pending().shot);
    book->forgetReview(5);
    TEST_ASSERT_EQUAL_UINT32(NO_SHOT, book->pending().shot);
}

// Once a shot was good there is nothing left to ask, until something changes.
void test_a_good_shot_settles_the_recipe_until_it_changes() {
    save(PERU);
    nextShot = 1;
    TEST_ASSERT_FALSE(drink().isSettled());
    reviewNow(Taste::GOOD, Strength::GOOD);
    TEST_ASSERT_TRUE(drink().isSettled());
    TEST_ASSERT_FALSE(drink(CAPPUCCINO).isSettled());
    restart();
    TEST_ASSERT_TRUE(drink().isSettled());

    Bean page = bean();
    page.name = "Peru 2"; // not a change to the recipe
    JsonDocument doc;
    writeBean(doc.to<JsonObject>(), page);
    TEST_ASSERT_NULL(book->save(doc.as<JsonObjectConst>(), page));
    TEST_ASSERT_TRUE(drink().isSettled());

    TEST_ASSERT_TRUE(book->adjust(ESPRESSO, 3, 18, 34, 0));
    TEST_ASSERT_FALSE(drink().isSettled());
}

void test_a_later_review_that_is_not_good_starts_the_questions_again() {
    save(PERU);
    nextShot = 1;
    reviewNow(Taste::GOOD, Strength::GOOD);
    reviewNow(Taste::GOOD, Strength::WEAK); // 33 g
    TEST_ASSERT_FALSE(drink().isSettled());
    uint32_t shot;
    TEST_ASSERT_TRUE(book->undo(ESPRESSO, shot)); // the old recipe, but it was weak
    TEST_ASSERT_FALSE(drink().isSettled());

    reviewNow(Taste::GOOD, Strength::GOOD);
    assertOutcome(Outcome::CHECK_PUCK, reviewNow(Taste::BITTER, Strength::WEAK)); // changes nothing, but was not good
    restart();
    TEST_ASSERT_FALSE(drink().isSettled());
}

void test_another_grind_for_the_bag_unsettles_every_drink_that_uses_it() {
    save(PERU);
    nextShot = 1;
    reviewNow(Taste::GOOD, Strength::GOOD, CAPPUCCINO);
    reviewNow(Taste::SOUR, Strength::WEAK);
    TEST_ASSERT_TRUE(drink(CAPPUCCINO).isSettled());
    TEST_ASSERT_TRUE(book->grindDone(ESPRESSO));
    TEST_ASSERT_FALSE(drink(CAPPUCCINO).isSettled());
}

void test_the_questions_can_be_turned_off() {
    save(PERU);
    TEST_ASSERT_TRUE(book->asksReviews());
    book->shotSaved(5, ESPRESSO);
    TEST_ASSERT_TRUE(book->setAsksReviews(false)); // also about the shot that waits
    TEST_ASSERT_EQUAL(MAX_REVIEW_ASKS, book->pending().asks);
    restart();
    TEST_ASSERT_FALSE(book->asksReviews());
    book->shotSaved(6, ESPRESSO);
    TEST_ASSERT_EQUAL(6, book->pending().shot); // may still be reviewed
    TEST_ASSERT_EQUAL(MAX_REVIEW_ASKS, book->pending().asks);

    TEST_ASSERT_TRUE(book->setAsksReviews(true)); // from the next shot on
    TEST_ASSERT_EQUAL(MAX_REVIEW_ASKS, book->pending().asks);
    book->shotSaved(7, ESPRESSO);
    TEST_ASSERT_EQUAL(0, book->pending().asks);
}

void test_a_page_cannot_settle_a_recipe() {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, PERU));
    for (JsonObject item : doc["drinks"].as<JsonArray>())
        item["settled"] = item["rev"] = 1;
    Bean stored;
    TEST_ASSERT_NULL(book->save(doc.as<JsonObjectConst>(), stored));
    TEST_ASSERT_FALSE(drink().isSettled());
    TEST_ASSERT_FALSE(drink(CAPPUCCINO).isSettled());
}

void test_the_last_recipe_and_the_own_profile_are_remembered() {
    save(PERU);
    TEST_ASSERT_TRUE(book->recent().bean.isEmpty());
    book->rememberProfile("9bar");
    book->select(CAPPUCCINO);
    book->select({});
    restart();
    TEST_ASSERT_TRUE(book->active().bean.isEmpty());
    TEST_ASSERT_TRUE(book->recent() == CAPPUCCINO);
    TEST_ASSERT_EQUAL_STRING("9bar", book->ownProfile().c_str());

    Bean stored = bean();
    stored.archived = true; // an empty bag is nothing to go back to
    JsonDocument doc;
    writeBean(doc.to<JsonObject>(), stored);
    TEST_ASSERT_NULL(book->save(doc.as<JsonObjectConst>(), stored));
    TEST_ASSERT_TRUE(book->recent().bean.isEmpty());
    TEST_ASSERT_TRUE(book->remove("bag1"));
    TEST_ASSERT_TRUE(book->recent().bean.isEmpty());
}

// The state file of an older version only knows what is in use.
void test_beans_in_use_before_an_update_are_the_last_ones() {
    save(PERU);
    File file = LittleFS.open("/b/state.json", "w");
    file.print(R"({"bean":"bag1","drink":"espresso"})");
    file.close();
    restart();
    TEST_ASSERT_TRUE(book->active() == ESPRESSO);
    TEST_ASSERT_TRUE(book->recent() == ESPRESSO);
    TEST_ASSERT_TRUE(book->ownProfile().isEmpty());
}

void test_the_recipe_changes_a_copy_of_the_profile() {
    BeanDrink recipe;
    recipe.temperature = 3;
    recipe.dose = 18;
    recipe.yield = 27;
    Profile weight = profile(R"({"id":"a","label":"A","type":"pro","temperature":89,"phases":[
        {"name":"Fill","phase":"preinfusion","valve":1,"duration":8,"temperature":0,"pump":50,
         "targets":[{"type":"volumetric","operator":"gte","value":4},{"type":"pressure","operator":"gte","value":4}]},
        {"name":"Brew","phase":"brew","valve":1,"duration":28,"temperature":88,"pump":100,
         "targets":[{"type":"volumetric","operator":"gte","value":36}]}]})");
    applyRecipe(recipe, weight);
    TEST_ASSERT_EQUAL_FLOAT(92, weight.temperature);
    TEST_ASSERT_EQUAL_FLOAT(0, weight.phases[0].temperature);
    TEST_ASSERT_EQUAL_FLOAT(91, weight.phases[1].temperature);
    TEST_ASSERT_EQUAL_FLOAT(3, weight.phases[0].targets[0].value);
    TEST_ASSERT_EQUAL_FLOAT(4, weight.phases[0].targets[1].value);
    TEST_ASSERT_EQUAL_FLOAT(27, weight.getTotalVolume());
    TEST_ASSERT_EQUAL_FLOAT(18, weight.dose);

    Profile ratio = profile(R"({"id":"a","label":"A","type":"pro","temperature":93,"dose":20,"phases":[
        {"name":"Brew","phase":"brew","valve":1,"duration":28,"pump":100,
         "targets":[{"type":"ratio","operator":"gte","value":2}]}]})");
    applyRecipe(recipe, ratio);
    TEST_ASSERT_EQUAL_FLOAT(27, ratio.getTotalVolume());

    Profile time = profile(R"({"id":"a","label":"A","type":"pro","temperature":93,"phases":[
        {"name":"Brew","phase":"brew","valve":1,"duration":28,"pump":100}]})");
    applyRecipe(recipe, time);
    TEST_ASSERT_EQUAL_FLOAT(27, time.getTotalVolume());

    recipe.temperature = 14;
    applyRecipe(recipe, time);
    TEST_ASSERT_EQUAL_FLOAT(100, time.temperature);
}

void test_only_a_ratio_depends_on_the_weighed_dose() {
    Profile ratio = profile(R"({"id":"a","label":"A","type":"pro","temperature":93,"dose":18.5,"phases":[
        {"name":"Brew","phase":"brew","valve":1,"duration":28,"pump":100,
         "targets":[{"type":"ratio","operator":"gte","value":2}]}]})");
    TEST_ASSERT_EQUAL_FLOAT(37, ratio.getTotalVolume());
    TEST_ASSERT_EQUAL_FLOAT(36, volumeWithDose(ratio, 18));
    ratio.phases[0].targets[0].type = TargetType::TARGET_TYPE_VOLUMETRIC;
    TEST_ASSERT_EQUAL_FLOAT(2, volumeWithDose(ratio, 18));
}

void test_the_display_writes_accents_without_them() {
    TEST_ASSERT_EQUAL_STRING("Cafe Joao Zolty", asciiText("Café João Żółty").c_str());
    TEST_ASSERT_EQUAL_STRING("Ruben's 50-50 ", asciiText("Rubén’s 50–50 ☕\n").c_str());
    TEST_ASSERT_EQUAL_STRING("a", asciiText("a\xC3").c_str()); // cut off
}

void test_a_name_without_any_letter_the_display_has_gets_another() {
    TEST_ASSERT_EQUAL_STRING("Beans", asciiName("コーヒー", "Beans").c_str());
    TEST_ASSERT_EQUAL_STRING("Beans", asciiName("Кофе (бар)", "Beans").c_str());
    TEST_ASSERT_EQUAL_STRING("No. 7", asciiName("№ No. 7", "Beans").c_str());
    TEST_ASSERT_EQUAL_STRING("Cafe", asciiName("Café", "Beans").c_str());
}

int main() {
    char folder[] = "/tmp/gaggimate-beans-XXXXXX"; // never the simulator's own sim_data
    if (mkdtemp(folder) == nullptr)
        return 1;
    std::filesystem::current_path(folder);
    UNITY_BEGIN();
    RUN_TEST(test_a_bag_survives_a_restart);
    RUN_TEST(test_wrong_input_is_refused);
    RUN_TEST(test_a_damaged_file_does_not_hide_the_other_bags);
    RUN_TEST(test_there_is_a_limit_to_the_number_of_bags);
    RUN_TEST(test_a_review_changes_the_recipe_and_undo_takes_it_back);
    RUN_TEST(test_a_page_from_before_an_undo_cannot_bring_the_change_back);
    RUN_TEST(test_only_shots_with_the_current_recipe_count);
    RUN_TEST(test_worse_goes_back_and_tries_something_else);
    RUN_TEST(test_one_bad_shot_does_not_take_back_a_change_that_was_good);
    RUN_TEST(test_thinking_again_about_a_shot_does_not_prove_the_change);
    RUN_TEST(test_a_review_that_could_not_be_stored_can_be_done_again);
    RUN_TEST(test_a_save_that_was_cut_off_is_finished_at_the_next_start);
    RUN_TEST(test_grind_advice_counts_after_done);
    RUN_TEST(test_a_grind_that_made_it_worse_is_advised_back);
    RUN_TEST(test_a_drink_can_have_its_own_grind);
    RUN_TEST(test_editing_by_hand_starts_a_new_recipe);
    RUN_TEST(test_an_old_page_cannot_overwrite_what_was_learned);
    RUN_TEST(test_renaming_keeps_what_was_learned);
    RUN_TEST(test_putting_the_bag_away_stops_using_it);
    RUN_TEST(test_it_asks_twice_at_most);
    RUN_TEST(test_a_good_shot_settles_the_recipe_until_it_changes);
    RUN_TEST(test_a_later_review_that_is_not_good_starts_the_questions_again);
    RUN_TEST(test_another_grind_for_the_bag_unsettles_every_drink_that_uses_it);
    RUN_TEST(test_the_questions_can_be_turned_off);
    RUN_TEST(test_a_page_cannot_settle_a_recipe);
    RUN_TEST(test_the_last_recipe_and_the_own_profile_are_remembered);
    RUN_TEST(test_beans_in_use_before_an_update_are_the_last_ones);
    RUN_TEST(test_the_recipe_changes_a_copy_of_the_profile);
    RUN_TEST(test_only_a_ratio_depends_on_the_weighed_dose);
    RUN_TEST(test_the_display_writes_accents_without_them);
    RUN_TEST(test_a_name_without_any_letter_the_display_has_gets_another);
    const int failures = UNITY_END();
    std::filesystem::current_path("/");
    std::filesystem::remove_all(folder);
    return failures;
}
