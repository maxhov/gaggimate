// How a shot runs and, above all, stops: BrewProcess and the other processes with real profiles on a fake clock.

#include <unity.h>

#include "FakeBoard.h"

#include <display/core/process/BrewProcess.h>
#include <display/core/process/GrindProcess.h>
#include <display/core/process/PumpProcess.h>
#include <display/core/process/SteamProcess.h>

static Profile profile(const char *json) {
    JsonDocument doc;
    TEST_ASSERT_FALSE(deserializeJson(doc, json));
    Profile result;
    TEST_ASSERT_TRUE(parseProfile(doc.as<JsonObject>(), result));
    return result;
}

// Preinfusion, then 9 bar until 36 g.
static const char *const WEIGHT_PROFILE = R"({"id":"a","label":"Test","type":"standard","temperature":93,"phases":[
    {"name":"Fill","phase":"preinfusion","valve":1,"duration":8,"temperature":90,"pump":50},
    {"name":"Brew","phase":"brew","valve":1,"duration":28,"pump":{"target":"pressure","pressure":9,"flow":0},
     "targets":[{"type":"volumetric","operator":"gte","value":36}]}]})";

static String onePhase(const char *type, const char *phase, const char *extra = "") {
    return String(R"({"label":"Test","type":")") + type + R"(","temperature":93)" + extra +
           R"(,"phases":[{"name":"Brew","phase":"brew","valve":1,"duration":20)" + phase + "}]}";
}

// Runs like the firmware does, until the time is over or the process ends. Returns the seconds it ran.
static float run(Process &process, float seconds, const std::function<void(float)> &each = nullptr) {
    const unsigned long started = millis();
    while (millis() - started < seconds * 1000 && process.isActive()) {
        delay(PROGRESS_INTERVAL);
        if (each)
            each((millis() - started) / 1000.0f);
        process.progress();
    }
    return (millis() - started) / 1000.0f;
}

static void assertReason(PhaseExitReason expected, const BrewProcess &shot) {
    TEST_ASSERT_EQUAL_INT(static_cast<int>(expected), static_cast<int>(shot.lastExitReason));
}

static void assertStopped(BrewProcess &shot) {
    TEST_ASSERT_FALSE(shot.isActive());
    TEST_ASSERT_FALSE(shot.isRelayActive());
    TEST_ASSERT_EQUAL_FLOAT(0, shot.getPumpValue());
    TEST_ASSERT_FALSE(shot.isAdvancedPump());
    TEST_ASSERT_EQUAL_FLOAT(0, shot.getPumpPressure());
    TEST_ASSERT_EQUAL_FLOAT(0, shot.getPumpFlow());
}

void test_phases_follow_each_other_by_time() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::TIME);
    TEST_ASSERT_TRUE(shot.isRelayActive());
    TEST_ASSERT_EQUAL_FLOAT(50, shot.getPumpValue());
    TEST_ASSERT_EQUAL_FLOAT(90, shot.getTemperature());
    TEST_ASSERT_FALSE(shot.isAdvancedPump());

    run(shot, 8.5f);
    TEST_ASSERT_EQUAL(1, shot.phaseIndex);
    assertReason(PhaseExitReason::DURATION, shot);
    TEST_ASSERT_TRUE(shot.isAdvancedPump());
    TEST_ASSERT_EQUAL_FLOAT(9, shot.getPumpPressure());
    TEST_ASSERT_EQUAL_FLOAT(93, shot.getTemperature()); // the profile's own, because the phase has none

    TEST_ASSERT_FLOAT_WITHIN(0.5f, 28, run(shot, 100));
    assertStopped(shot);
    TEST_ASSERT_TRUE(shot.isComplete());
}

void test_shot_by_weight_stops_at_the_weight_and_not_by_time() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC);
    run(shot, 8.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 36, run(shot, 100, [&](float t) { shot.updateVolume(t); })); // 1 g/s
    assertReason(PhaseExitReason::TARGET_VOLUMETRIC, shot);
    assertStopped(shot);
    TEST_ASSERT_FALSE(shot.isComplete()); // still collects the last drops
    delay(PREDICTIVE_TIME + 100);
    TEST_ASSERT_TRUE(shot.isComplete());
}

void test_shot_by_weight_stops_early_for_the_drops_that_still_follow() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC, 1500);
    run(shot, 8.5f);
    run(shot, 100, [&](float t) { shot.updateVolume(2 * t); }); // 2 g/s, so 3 g too early
    TEST_ASSERT_FLOAT_WITHIN(0.4f, 33, shot.currentVolume);
}

void test_a_jump_on_the_scale_stops_at_most_8_grams_early() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC, 3900);
    run(shot, 8.5f);
    run(shot, 1, [&](float t) { shot.updateVolume(t < 0.5f ? 0.1 : 27.5); });
    TEST_ASSERT_TRUE(shot.isActive());
    run(shot, 1, [&](float) { shot.updateVolume(28.5); });
    TEST_ASSERT_FALSE(shot.isActive());
}

void test_the_cup_is_not_counted_before_the_scale_is_reset() {
    const char *phase = R"(,"pump":100,"targets":[{"type":"volumetric","operator":"gte","value":36}])";
    const Profile weightOnly = profile(onePhase("standard", phase).c_str());
    // The reset reaches the scale up to half a second after the shot started. Coffee comes after 6 s, at 2 g/s.
    const auto coffee = [](float t) { return std::max(0.0f, 2 * (t - 6)); };
    BrewProcess late(weightOnly, ProcessTarget::VOLUMETRIC);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 24, run(late, 100, [&](float t) { late.updateVolume(t < 0.5f ? 60 : coffee(t)); }));
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 36, late.currentVolume);

    BrewProcess lost(weightOnly, ProcessTarget::VOLUMETRIC); // the reset never arrives
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 24, run(lost, 100, [&](float t) { lost.updateVolume(60 + coffee(t)); }));

    BrewProcess lighter(weightOnly, ProcessTarget::VOLUMETRIC); // lighter cup than at the reset before
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 24, run(lighter, 100, [&](float t) { lighter.updateVolume(t < 0.5f ? -190 : coffee(t)); }));
}

void test_shot_without_a_working_scale_stops_after_5_minutes() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC);
    run(shot, 8.5f);
    TEST_ASSERT_FLOAT_WITHIN(1, 300, run(shot, 1000, [&](float) { shot.updateVolume(0); }));
    assertReason(PhaseExitReason::SAFETY, shot);
    assertStopped(shot);
}

void test_pro_profile_also_stops_by_time() {
    const String json = onePhase("pro", R"(,"pump":100,"targets":[{"type":"volumetric","value":36}])");
    BrewProcess shot(profile(json.c_str()), ProcessTarget::VOLUMETRIC);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 20, run(shot, 100));
    assertReason(PhaseExitReason::DURATION, shot);
}

void test_weight_as_a_ratio_of_the_dose() {
    const char *phase = R"(,"pump":100,"targets":[{"type":"ratio","operator":"gte","value":2}])";
    BrewProcess shot(profile(onePhase("standard", phase, R"(,"dose":18)").c_str()), ProcessTarget::VOLUMETRIC);
    TEST_ASSERT_EQUAL_FLOAT(36, shot.getBrewVolume());
    run(shot, 2); // the first drops come later
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 36, run(shot, 100, [&](float t) { shot.updateVolume(t); }));
    assertReason(PhaseExitReason::TARGET_RATIO, shot);

    BrewProcess withoutDose(profile(onePhase("standard", phase).c_str()), ProcessTarget::VOLUMETRIC);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 20, run(withoutDose, 100, [&](float t) { withoutDose.updateVolume(t); }));
}

void test_phase_stops_at_a_pressure_a_flow_or_an_amount_of_water() {
    BrewProcess pressure(profile(onePhase("pro", R"(,"pump":100,"targets":[{"type":"pressure","value":4}])").c_str()),
                         ProcessTarget::TIME);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 4, run(pressure, 100, [&](float t) { pressure.updatePressure(t); }));
    assertReason(PhaseExitReason::TARGET_PRESSURE, pressure);

    BrewProcess flow(profile(onePhase("pro", R"(,"pump":100,"targets":[{"type":"flow","operator":"lte","value":2}])").c_str()),
                     ProcessTarget::TIME);
    flow.updateFlow(8);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 6, run(flow, 100, [&](float t) { flow.updateFlow(8 - t); }));
    assertReason(PhaseExitReason::TARGET_FLOW, flow);

    BrewProcess water(profile(onePhase("pro", R"(,"pump":100,"targets":[{"type":"pumped","value":10}])").c_str()),
                      ProcessTarget::TIME);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 10, run(water, 100, [&](float t) { water.updateWaterPumped(t); }));
    assertReason(PhaseExitReason::TARGET_PUMPED, water);
}

void test_water_is_counted_from_the_start_of_the_phase() {
    BrewProcess shot(profile(R"({"label":"Test","type":"pro","temperature":93,"phases":[
        {"name":"1","phase":"preinfusion","valve":1,"duration":5,"pump":100},
        {"name":"2","phase":"brew","valve":1,"duration":60,"pump":100,"targets":[{"type":"pumped","value":10}]}]})"),
                     ProcessTarget::TIME);
    float water = 0;
    const auto pump = [&](float) { shot.updateWaterPumped(water += 0.2f); }; // 2 ml/s
    run(shot, 5.2f, pump);
    TEST_ASSERT_EQUAL(1, shot.phaseIndex);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 5, run(shot, 60, pump));
}

void test_held_flush_runs_until_the_button_is_released() {
    Profile flush = profile(onePhase("standard", R"(,"pump":100)").c_str());
    flush.phases.push_back(flush.phases[0]);
    flush.phases[1].duration = 1;
    BrewProcess shot(flush, ProcessTarget::TIME);
    shot.release(); // not a held phase: no effect
    run(shot, 1);
    TEST_ASSERT_EQUAL(0, shot.phaseIndex);
    shot.holdPhase = true;
    shot.release();
    run(shot, 0.2f);
    TEST_ASSERT_EQUAL(1, shot.phaseIndex); // the release ends one phase, not all
    assertReason(PhaseExitReason::HOLD_RELEASED, shot);
    run(shot, 5);
    assertStopped(shot);
}

static float pressureAt(const char *transition, float seconds) {
    BrewProcess shot(profile((String(R"({"label":"Test","type":"pro","temperature":93,"phases":[
        {"name":"1","phase":"preinfusion","valve":1,"duration":2,"pump":{"target":"pressure","pressure":2,"flow":0}},
        {"name":"2","phase":"brew","valve":1,"duration":20,"pump":{"target":"pressure","pressure":10,"flow":0},"transition":)") +
                              transition + "}]}")
                                 .c_str()),
                     ProcessTarget::TIME);
    shot.updatePressure(4);
    while (shot.phaseIndex == 0)
        run(shot, 0.1f);
    delay(seconds * 1000);
    return shot.getPumpPressure();
}

void test_pressure_moves_to_the_next_phase_as_chosen() {
    TEST_ASSERT_EQUAL_FLOAT(10, pressureAt(R"({"type":"instant","duration":4})", 0));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 4, pressureAt(R"({"type":"linear","duration":4})", 1));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 2.5f, pressureAt(R"({"type":"ease-in","duration":4})", 1));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 5.5f, pressureAt(R"({"type":"ease-out","duration":4})", 1));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 3, pressureAt(R"({"type":"ease-in-out","duration":4})", 1));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 9, pressureAt(R"({"type":"ease-in-out","duration":4})", 3));
    TEST_ASSERT_EQUAL_FLOAT(10, pressureAt(R"({"type":"linear","duration":4})", 5));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 6, pressureAt(R"({"type":"linear"})", 10)); // over the whole phase
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 7,
                             pressureAt(R"({"type":"linear","duration":4,"adaptive":true})", 2)); // from the 4 bar it has
}

void test_pressure_can_follow_the_weight_or_the_water() {
    const auto shot = [](const char *target) {
        return profile(onePhase("pro", (String(R"(,"pump":{"target":"pressure","pressure":8,"flow":0},"targets":[{"type":")") +
                                        target + R"(","value":40}],"transition":{"type":"linear","target":")" + target + R"("})")
                                           .c_str())
                           .c_str());
    };
    BrewProcess weight(shot("volumetric"), ProcessTarget::VOLUMETRIC);
    delay(2000); // the first drops come later
    weight.updateVolume(10);
    TEST_ASSERT_EQUAL_FLOAT(2, weight.getPumpPressure());
    BrewProcess water(shot("pumped"), ProcessTarget::TIME);
    water.updateWaterPumped(30);
    TEST_ASSERT_EQUAL_FLOAT(6, water.getPumpPressure());
}

void test_phase_can_keep_the_flow_it_finds() {
    BrewProcess shot(profile(R"({"label":"Test","type":"pro","temperature":93,"phases":[
        {"name":"1","phase":"preinfusion","valve":1,"duration":2,"pump":{"target":"pressure","pressure":9,"flow":0}},
        {"name":"2","phase":"brew","valve":1,"duration":20,"pump":{"target":"flow","pressure":9,"flow":-1},
         "transition":{"type":"instant","adaptive":true}}]})"),
                     ProcessTarget::TIME);
    shot.updateFlow(2.5f);
    run(shot, 2.5f);
    shot.updateFlow(7);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PumpTarget::PUMP_TARGET_FLOW), static_cast<int>(shot.getPumpTarget()));
    TEST_ASSERT_EQUAL_FLOAT(2.5f, shot.getPumpFlow());
}

void test_learns_how_much_still_drips_after_the_pump_stops() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC, 1000);
    run(shot, 8.5f);
    run(shot, 100, [&](float t) { shot.updateVolume(2 * t); });
    shot.updateVolume(37);                                      // 1 g too much at 2 g/s
    TEST_ASSERT_FLOAT_WITHIN(30, 1250, shot.getNewDelayTime()); // half a second late, of which half is corrected
    shot.updateVolume(60);                                      // cup lifted or scale touched
    TEST_ASSERT_EQUAL_FLOAT(-1, shot.getNewDelayTime());        // not learned
    BrewProcess noScale(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC, 1000);
    TEST_ASSERT_EQUAL_FLOAT(-1, noScale.getNewDelayTime());
}

void test_the_stop_settles_when_the_drip_differs_per_shot() {
    // The delay that would have been right for each shot differs. The next stop must not chase the last one.
    double learned = 700, lowest = 5000, highest = 0;
    for (int i = 0; i < 12; i++) {
        BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC, learned);
        run(shot, 8.5f);
        run(shot, 100, [&](float t) { shot.updateVolume(2 * t); });
        const double needed = i % 2 ? 550 : 850;
        shot.updateVolume(36 + (needed - learned) / 1000 * 2);
        learned = shot.getNewDelayTime();
        if (i >= 4) {
            lowest = std::min(lowest, learned);
            highest = std::max(highest, learned);
        }
    }
    TEST_ASSERT_LESS_THAN_FLOAT(150, highest - lowest); // chasing the last shot would give 300
    TEST_ASSERT_FLOAT_WITHIN(100, 700, (highest + lowest) / 2);
}

void test_learns_nothing_from_a_shot_stopped_by_hand() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::VOLUMETRIC, 1000);
    run(shot, 8.5f);
    run(shot, 10, [&](float t) { shot.updateVolume(2 * t); });
    shot.stop();
    assertStopped(shot);
    assertReason(PhaseExitReason::ABORTED, shot);
    const unsigned long stopped = shot.finished;
    delay(8000);
    shot.updateVolume(37); // something else is put on the scale
    shot.progress();
    TEST_ASSERT_TRUE(shot.isComplete());
    TEST_ASSERT_EQUAL_UINT32(stopped, shot.finished);
    TEST_ASSERT_EQUAL_FLOAT(-1, shot.getNewDelayTime());
}

void test_a_finished_shot_stays_finished() {
    BrewProcess shot(profile(WEIGHT_PROFILE), ProcessTarget::TIME);
    run(shot, 100);
    const unsigned long finished = shot.finished;
    delay(1000);
    shot.stop();
    TEST_ASSERT_EQUAL_UINT32(finished, shot.finished);
    assertReason(PhaseExitReason::DURATION, shot);
}

void test_steam_and_hot_water_stop_by_themselves() {
    SteamProcess steam;
    TEST_ASSERT_EQUAL_FLOAT(4, steam.getPumpValue());
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 600, run(steam, 1000));
    TEST_ASSERT_EQUAL_FLOAT(0, steam.getPumpValue());
    TEST_ASSERT_TRUE(steam.isComplete());

    PumpProcess water;
    TEST_ASSERT_EQUAL_FLOAT(100, water.getPumpValue());
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 120, run(water, 1000));
    TEST_ASSERT_EQUAL_FLOAT(0, water.getPumpValue());
    TEST_ASSERT_TRUE(water.isComplete());
}

void test_grinder_stops_by_time_or_by_weight() {
    GrindProcess timed(ProcessTarget::TIME, 12000);
    TEST_ASSERT_TRUE(timed.isAltRelayActive());
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 12, run(timed, 100));
    TEST_ASSERT_FALSE(timed.isAltRelayActive());

    GrindProcess weighed(ProcessTarget::VOLUMETRIC, 0, 18, 500);
    run(weighed, 100, [&](float t) { weighed.updateVolume(2 * t); });
    TEST_ASSERT_FALSE(weighed.isAltRelayActive());
    TEST_ASSERT_FLOAT_WITHIN(0.4f, 17, weighed.currentVolume); // the last gram still falls
}

void test_profile_is_the_same_after_saving_and_loading() {
    const char *json = R"({"id":"x1","label":"Naam é","type":"pro","description":"d","temperature":92.5,"dose":18,
        "favorite":true,"selected":true,"utility":true,"phases":[
        {"name":"1","phase":"preinfusion","valve":0,"duration":2.5,"temperature":88,"transition":{"type":"ease-in","target":"volumetric","duration":3,"adaptive":true},"pump":{"target":"flow","pressure":3,"flow":-1},"targets":[{"type":"volumetric","operator":"gte","value":1},{"type":"ratio","operator":"lte","value":2}]},
        {"name":"2","phase":"brew","valve":1,"duration":3,"temperature":0,"transition":{"type":"ease-out","target":"pumped","duration":0,"adaptive":false},"pump":{"target":"pressure","pressure":9,"flow":0},"targets":[{"type":"pressure","operator":"gte","value":3},{"type":"flow","operator":"lte","value":4},{"type":"pumped","operator":"gte","value":5}]},
        {"name":"3","phase":"brew","valve":1,"duration":4,"temperature":0,"transition":{"type":"ease-in-out","target":"time","duration":0,"adaptive":false},"pump":70},
        {"name":"4","phase":"brew","valve":1,"duration":4,"temperature":0,"transition":{"type":"linear","target":"time","duration":0,"adaptive":false},"pump":0},
        {"name":"5","phase":"brew","valve":1,"duration":4,"temperature":0,"transition":{"type":"instant","target":"time","duration":0,"adaptive":false},"pump":0}]})";
    JsonDocument original, saved;
    deserializeJson(original, json);
    JsonObject target = saved.to<JsonObject>();
    writeProfile(target, profile(json));
    String text;
    serializeJson(saved, text);
    TEST_ASSERT_TRUE_MESSAGE(original == saved, text.c_str());
}

void test_missing_description_stays_empty() { TEST_ASSERT_EQUAL_STRING("", profile(WEIGHT_PROFILE).description.c_str()); }

void test_broken_profile_is_refused() {
    for (const char *json :
         {"null", "{}", R"({"label":"a","phases":[{}]})", R"({"type":"pro","phases":[{}]})", R"({"label":"a","type":"pro"})",
          R"({"label":"a","type":"pro","phases":[]})", R"({"label":"a","type":"pro","phases":"none"})"}) {
        JsonDocument doc;
        deserializeJson(doc, json);
        Profile result;
        TEST_ASSERT_FALSE_MESSAGE(parseProfile(doc.as<JsonObject>(), result), json);
    }
}

void test_changing_the_target_on_the_brew_screen() {
    Profile p = profile(WEIGHT_PROFILE);
    TEST_ASSERT_TRUE(p.isVolumetric());
    TEST_ASSERT_EQUAL(2, p.getPhaseCount());
    TEST_ASSERT_EQUAL_FLOAT(36, p.getTotalDuration());
    p.adjustDuration(4); // only the brew phase
    TEST_ASSERT_EQUAL_FLOAT(8, p.phases[0].duration);
    TEST_ASSERT_EQUAL_FLOAT(32, p.phases[1].duration);
    p.adjustDuration(-100);
    TEST_ASSERT_EQUAL_FLOAT(0.5f, p.phases[1].duration);
    p.adjustVolumetricTarget(4);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 40, p.getTotalVolume());
    p.removeVolumetricTarget();
    TEST_ASSERT_FALSE(p.isVolumetric());

    Profile ratio = profile(
        onePhase("pro", R"(,"pump":100,"targets":[{"type":"pressure","value":9},{"type":"ratio","value":2}])", R"(,"dose":18)")
            .c_str());
    ratio.adjustVolumetricTarget(4);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 40, ratio.getTotalVolume());
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 20, ratio.dose);
    ratio.removeVolumetricTarget();
    TEST_ASSERT_EQUAL(1, ratio.phases[0].targets.size());
}

void test_lowering_the_weight_too_far_can_be_undone() {
    for (const char *target : {"volumetric", "ratio"}) {
        Profile p =
            profile(onePhase("standard", (String(R"(,"pump":100,"targets":[{"type":")") + target + R"(","value":2}])").c_str(),
                             R"(,"dose":2)")
                        .c_str());
        for (int i = 0; i < 10; i++)
            p.adjustVolumetricTarget(-1);
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.001f, 1, p.getTotalVolume(), target);
        for (int i = 0; i < 9; i++)
            p.adjustVolumetricTarget(1);
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.001f, 10, p.getTotalVolume(), target);

        BrewProcess shot(p, ProcessTarget::VOLUMETRIC);
        run(shot, 2); // the first drops come later
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.3f, 10, run(shot, 400, [&](float t) { shot.updateVolume(t); }), target);
    }
}

void setUp() { board::reset(); }
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_phases_follow_each_other_by_time);
    RUN_TEST(test_shot_by_weight_stops_at_the_weight_and_not_by_time);
    RUN_TEST(test_shot_by_weight_stops_early_for_the_drops_that_still_follow);
    RUN_TEST(test_a_jump_on_the_scale_stops_at_most_8_grams_early);
    RUN_TEST(test_the_cup_is_not_counted_before_the_scale_is_reset);
    RUN_TEST(test_shot_without_a_working_scale_stops_after_5_minutes);
    RUN_TEST(test_pro_profile_also_stops_by_time);
    RUN_TEST(test_weight_as_a_ratio_of_the_dose);
    RUN_TEST(test_phase_stops_at_a_pressure_a_flow_or_an_amount_of_water);
    RUN_TEST(test_water_is_counted_from_the_start_of_the_phase);
    RUN_TEST(test_held_flush_runs_until_the_button_is_released);
    RUN_TEST(test_pressure_moves_to_the_next_phase_as_chosen);
    RUN_TEST(test_pressure_can_follow_the_weight_or_the_water);
    RUN_TEST(test_phase_can_keep_the_flow_it_finds);
    RUN_TEST(test_learns_how_much_still_drips_after_the_pump_stops);
    RUN_TEST(test_the_stop_settles_when_the_drip_differs_per_shot);
    RUN_TEST(test_learns_nothing_from_a_shot_stopped_by_hand);
    RUN_TEST(test_a_finished_shot_stays_finished);
    RUN_TEST(test_steam_and_hot_water_stop_by_themselves);
    RUN_TEST(test_grinder_stops_by_time_or_by_weight);
    RUN_TEST(test_profile_is_the_same_after_saving_and_loading);
    RUN_TEST(test_missing_description_stays_empty);
    RUN_TEST(test_broken_profile_is_refused);
    RUN_TEST(test_changing_the_target_on_the_brew_screen);
    RUN_TEST(test_lowering_the_weight_too_far_can_be_undone);
    return UNITY_END();
}
