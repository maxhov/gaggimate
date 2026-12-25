// What the machine changes after a review: one small step, within limits, and never in circles.

#include <unity.h>

#include <display/core/BeanLearning.h>

using namespace learning;

static Input review(Taste taste, Strength strength, float seconds = 30) {
    Input input;
    input.taste = taste;
    input.strength = strength;
    input.shot.seconds = seconds;
    input.values = {0, 36, 4.6f};
    input.dose = 18;
    return input;
}

static void assertStep(Step expected, const Input &input) {
    const Decision decision = decide(input);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Outcome::ADJUST), static_cast<int>(decision.outcome));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(decision.step));
}

static void assertOutcome(Outcome expected, const Input &input) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(decide(input).outcome));
}

void test_a_good_shot_changes_nothing() {
    const Decision decision = decide(review(Taste::GOOD, Strength::GOOD));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Outcome::KEEP), static_cast<int>(decision.outcome));
    TEST_ASSERT_EQUAL_FLOAT(36, decision.values.yield);
}

void test_every_review_has_its_own_step() {
    assertStep(Step::FINER, review(Taste::SOUR, Strength::GOOD, 18));
    assertStep(Step::WARMER, review(Taste::SOUR, Strength::GOOD));
    assertStep(Step::WARMER, review(Taste::SOUR, Strength::GOOD, 50));
    assertStep(Step::COOLER, review(Taste::BITTER, Strength::GOOD, 18));
    assertStep(Step::COOLER, review(Taste::BITTER, Strength::GOOD));
    assertStep(Step::COARSER, review(Taste::BITTER, Strength::GOOD, 50));
    assertStep(Step::LESS, review(Taste::GOOD, Strength::WEAK));
    assertStep(Step::MORE, review(Taste::GOOD, Strength::STRONG));
    assertStep(Step::FINER, review(Taste::SOUR, Strength::WEAK));
    assertStep(Step::COARSER, review(Taste::BITTER, Strength::STRONG));
    assertStep(Step::MORE, review(Taste::SOUR, Strength::STRONG));
    assertOutcome(Outcome::CHECK_PUCK, review(Taste::BITTER, Strength::WEAK));
}

void test_steps_are_small() {
    TEST_ASSERT_EQUAL_FLOAT(1, decide(review(Taste::SOUR, Strength::GOOD)).values.temperature);
    TEST_ASSERT_EQUAL_FLOAT(33, decide(review(Taste::GOOD, Strength::WEAK)).values.yield);
    TEST_ASSERT_EQUAL_FLOAT(4.4f, decide(review(Taste::SOUR, Strength::WEAK)).values.grind);
}

void test_the_grinder_can_count_the_other_way() {
    Input input = review(Taste::SOUR, Strength::WEAK);
    input.grinder = {1, false};
    TEST_ASSERT_EQUAL_FLOAT(5.6f, decide(input).values.grind);
}

void test_an_unknown_grind_still_gives_advice() {
    Input input = review(Taste::SOUR, Strength::WEAK);
    input.values.grind = 0;
    assertStep(Step::FINER, input);
    TEST_ASSERT_EQUAL_FLOAT(0, decide(input).values.grind);
}

// A shot that ends by time always takes as long, so its weight tells how fast it ran.
void test_a_shot_by_time_is_judged_by_its_weight() {
    Input input = review(Taste::SOUR, Strength::GOOD, 28);
    input.shot.endedByTime = true;
    assertStep(Step::WARMER, input);
    input.shot.weight = 46;
    assertStep(Step::FINER, input);
}

void test_a_bad_shot_does_not_count() {
    Input input = review(Taste::SOUR, Strength::GOOD);
    input.shot.temperatureError = -2.5f;
    assertOutcome(Outcome::TOO_COLD, input);
    input.shot.temperatureError = -1.5f;
    assertStep(Step::WARMER, input);

    input.shot.stoppedByHand = true; // the normal way to stop without a scale
    assertStep(Step::WARMER, input);
    input.shot.weight = 20;
    assertOutcome(Outcome::TOO_SHORT, input);
    input.shot.weight = 0;
    input.shot.seconds = 12;
    assertOutcome(Outcome::TOO_SHORT, input);
}

void test_limits_lead_to_the_other_step() {
    Input input = review(Taste::SOUR, Strength::GOOD);
    input.values.temperature = 3;
    assertStep(Step::FINER, input);
    input.start = 1; // set by hand, so there is more room
    assertStep(Step::WARMER, input);

    input = review(Taste::GOOD, Strength::WEAK);
    input.values.yield = 28;
    assertStep(Step::FINER, input);
    input = review(Taste::GOOD, Strength::STRONG);
    input.values.yield = 44;
    assertStep(Step::COARSER, input);
}

void test_a_recipe_outside_the_limits_can_come_back() {
    Input input = review(Taste::GOOD, Strength::WEAK);
    input.values.yield = 60; // lungo
    assertStep(Step::LESS, input);
}

void test_worse_than_before_takes_the_change_back() {
    Input input = review(Taste::BITTER, Strength::WEAK);
    input.previous = {Step::WARMER, 1, 1};
    const Decision decision = decide(input);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Outcome::REVERT), static_cast<int>(decision.outcome));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(Step::COOLER), static_cast<int>(decision.step));
}

void test_a_step_that_failed_is_not_tried_again() {
    Input input = review(Taste::GOOD, Strength::WEAK);
    input.failed = mask(Step::LESS);
    assertStep(Step::FINER, input);
    input.failed |= mask(Step::FINER);
    assertOutcome(Outcome::STUCK, input);
}

// Weak, then strong after less in the cup: go back halfway instead of all the way.
void test_going_back_takes_half_a_step() {
    Input input = review(Taste::GOOD, Strength::STRONG);
    input.values.yield = 33;
    input.previous = {Step::LESS, 3, 1};
    TEST_ASSERT_EQUAL_FLOAT(34.5f, decide(input).values.yield);
    input.previous = {Step::LESS, 1, 1};
    assertStep(Step::COARSER, input);

    input = review(Taste::BITTER, Strength::STRONG);
    input.previous = {Step::FINER, 0.2f, 2};
    assertStep(Step::COOLER, input);
}

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_a_good_shot_changes_nothing);
    RUN_TEST(test_every_review_has_its_own_step);
    RUN_TEST(test_steps_are_small);
    RUN_TEST(test_the_grinder_can_count_the_other_way);
    RUN_TEST(test_an_unknown_grind_still_gives_advice);
    RUN_TEST(test_a_shot_by_time_is_judged_by_its_weight);
    RUN_TEST(test_a_bad_shot_does_not_count);
    RUN_TEST(test_limits_lead_to_the_other_step);
    RUN_TEST(test_a_recipe_outside_the_limits_can_come_back);
    RUN_TEST(test_worse_than_before_takes_the_change_back);
    RUN_TEST(test_a_step_that_failed_is_not_tried_again);
    RUN_TEST(test_going_back_takes_half_a_step);
    return UNITY_END();
}
