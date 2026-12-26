"""Bags of beans: choosing one, reviewing a shot and what the machine learns from it."""

import os
import time
import unittest

from simulator import BREW, SIZE, STANDBY, Simulator, wait_for


def at(x, y):
    """Pixels from the middle of the screen, as the screens are drawn."""
    return 0.5 + x / SIZE, 0.5 + y / SIZE


CHOOSE, SETTINGS = at(-160, -20), at(160, -20)  # with beans in use
PROFILE, BEANS = at(-49, -140), at(49, -140)  # the switch
USE, LATER, OK, DONE, UNDO = at(0, 126), at(0, 166), at(0, 104), at(82, 104), at(-82, 104)
REVIEW_SHOT = at(-82, 126)  # next to "Use this"
SOUR, GOOD_TASTE, WEAK, GOOD_STRENGTH = at(-134, -52), at(0, -52), at(-134, 72), at(0, 72)
WARMER, SAVE, SAVE_AS_NEW = at(80, -54), at(-100, 130), at(97, 130)

PROFILE_NAME = (0.25, 0.36, 0.75, 0.62)  # left, top, right and bottom of what the Brew screen tells about the profile

SETTINGS_WITH_SCALE, NO_WEIGHT = at(160, 10), at(140, 16)


class BeansTest(unittest.TestCase):
    def simulator(self, **settings):
        self.sim = Simulator({"idleBrightnessTimeout": 0, "standbyTimeout": 900, **settings})
        self.addCleanup(self.sim.close)
        self.profile = next(p for p in self.sim.request("profiles:list")["profiles"] if not p["utility"])
        self.bean = self.ask(
            "save",
            beans={
                "name": "Peru",
                "grind": 4.6,
                "drinks": [
                    {"id": "espresso", "name": "Espresso", "profileId": self.profile["id"], "temperature": -1, "dose": 18, "yield": 36},
                    {"id": "cappuccino", "name": "Cappuccino", "profileId": self.profile["id"], "dose": 18, "yield": 30},
                ],
            },
        )["id"]
        self.espresso = {"bean": self.bean, "drink": "espresso"}
        return self.sim

    def ask(self, name, **values):
        answer = self.sim.request("beans:" + name, **values)
        self.assertNotIn("error", answer)
        return answer

    def drink(self, number=0):
        return self.ask("list")["beans"][0]["drinks"][number]

    def to_brew(self):
        self.sim.tap()
        self.assertTrue(wait_for(lambda: self.sim.mode() == BREW))
        time.sleep(1)

    def tap(self, *positions):
        for position in positions:
            time.sleep(0.7)  # a new question ignores touches for a moment
            self.sim.tap(position)

    def shot(self, warm=True):
        if warm:
            target = self.sim.state()["target"]
            self.assertTrue(wait_for(lambda: self.sim.state()["temperature"] > target - 1, 50), "never warm")
        self.sim.key("1", 1)
        self.assertTrue(wait_for(self.sim.active))
        time.sleep(16 if warm else 9)
        self.sim.key("1", 0)
        self.assertTrue(wait_for(lambda: self.ask("list")["pending"], 10), "the shot does not wait for a review")
        time.sleep(0.6)

    def test_a_shot_is_reviewed_on_the_screen_and_the_next_one_changes(self):
        sim = self.simulator()
        self.to_brew()
        self.tap(BEANS, USE)  # no bag was used before, so it asks which one
        self.assertTrue(wait_for(lambda: self.ask("list")["active"] == self.espresso))
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 92))
        self.shot()
        self.tap(GOOD_TASTE, WEAK)
        self.assertTrue(wait_for(lambda: self.drink()["yield"] == 33))
        self.assertIsNone(self.ask("list")["pending"])
        self.assertEqual(30, self.drink(1)["yield"])
        notes = sim.request("history:notes:get", id="0")["notes"]
        self.assertEqual(("Peru", "4.6", "18.0", "balanced", "weak"), tuple(notes[k] for k in ("beanType", "grindSetting", "doseIn", "balanceTaste", "strength")))
        self.assertTrue(notes["bean"]["learned"])
        self.tap(UNDO)
        self.assertTrue(wait_for(lambda: self.drink()["yield"] == 36))
        self.assertFalse(sim.request("history:notes:get", id="0")["notes"]["bean"]["learned"])
        self.assertEqual(self.profile["phases"], sim.request("profiles:load", id=self.profile["id"])["profile"]["phases"])

    def test_a_shot_is_reviewed_on_the_web_page_and_grind_advice_waits_for_done(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.shot()
        answer = self.ask("review", shot=0, taste="sour", strength="weak")
        self.assertEqual(("change", "finer"), (answer["result"]["outcome"], answer["result"]["step"]))
        self.assertEqual(4.6, round(self.ask("list")["beans"][0]["grind"], 2))
        # Editing the notes later cannot make the shot count again
        sim.request("history:notes:save", id="0", notes={"id": "0", "notes": "nice", "bean": {"learned": False}})
        self.assertTrue(sim.request("history:notes:get", id="0")["notes"]["bean"]["learned"])
        self.assertTrue(self.ask("review", shot=0, taste="sour", strength="weak")["result"]["outdated"])
        self.tap(DONE)  # the screen went from the review to the advice by itself
        self.assertTrue(wait_for(lambda: round(self.ask("list")["beans"][0]["grind"], 2) == 4.4))

    def test_the_switch_goes_back_to_what_each_side_used_last(self):
        sim = self.simulator()
        own = {**self.profile, "id": "own", "label": "Own", "temperature": 88, "favorite": True}
        sim.request("profiles:save", profile=own)
        sim.request("profiles:select", id="own")
        cappuccino = {"bean": self.bean, "drink": "cappuccino"}
        self.ask("select", **cappuccino)
        self.to_brew()
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 93))
        self.tap(PROFILE)
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 88))
        self.assertIsNone(self.ask("list")["active"])
        self.assertEqual(cappuccino, self.ask("list")["last"])
        sim.restart()
        self.to_brew()
        self.assertEqual(88, sim.state()["target"])
        self.tap(BEANS)
        self.assertTrue(wait_for(lambda: self.ask("list")["active"] == cappuccino))
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 93))
        self.tap(CHOOSE, at(-78, -42), USE)  # the bags, not the profiles
        self.assertTrue(wait_for(lambda: self.ask("list")["active"] == self.espresso))
        # Without the bag the own profile comes back
        self.ask("delete", id=self.bean)
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 88))
        self.tap(BEANS)  # the switch is gone too
        self.assertIsNone(self.ask("list")["active"])

    def test_the_profile_side_asks_nothing(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.shot()
        self.tap(LATER)
        self.ask("select", bean="", drink="")
        sim.state({"tp": "req:change-mode", "mode": STANDBY})
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY))
        self.to_brew()
        self.tap(GOOD_TASTE, WEAK)
        self.assertIsNotNone(self.ask("list")["pending"])
        self.assertEqual(36, self.drink()["yield"])

    def test_after_a_good_shot_it_only_asks_when_wanted(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.shot()
        self.tap(GOOD_TASTE, GOOD_STRENGTH)
        self.assertTrue(wait_for(lambda: self.drink()["settled"] == self.drink()["rev"]))
        self.tap(OK)
        self.shot()
        self.tap(GOOD_TASTE, WEAK)  # nothing asks, so these do nothing
        self.assertEqual(1, self.ask("list")["pending"]["shot"])
        self.assertEqual(36, self.drink()["yield"])
        self.tap(CHOOSE, REVIEW_SHOT, GOOD_TASTE, WEAK)
        self.assertTrue(wait_for(lambda: self.drink()["yield"] == 33))
        self.assertNotEqual(self.drink()["settled"], self.drink()["rev"])
        self.assertTrue(sim.request("history:notes:get", id="1")["notes"]["bean"]["learned"])

    def test_with_the_questions_off_it_only_asks_when_wanted(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.assertIs(False, self.ask("reviews", ask=False)["askReviews"])
        self.assertIn("error", sim.request("beans:reviews"))  # nothing said, so nothing changes
        self.to_brew()
        self.shot()
        self.tap(GOOD_TASTE, WEAK)  # nothing asks, so these do nothing
        self.assertIsNotNone(self.ask("list")["pending"])
        self.assertEqual(36, self.drink()["yield"])
        self.tap(CHOOSE, REVIEW_SHOT, GOOD_TASTE, WEAK)
        self.assertTrue(wait_for(lambda: self.drink()["yield"] == 33))

    def test_later_asks_once_more_after_the_next_wake_up(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.shot(warm=False)
        self.tap(LATER)
        time.sleep(1)
        self.tap(SOUR, WEAK)  # nothing asks, so these do nothing
        self.assertIsNotNone(self.ask("list")["pending"])
        sim.state({"tp": "req:change-mode", "mode": STANDBY})
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY))
        self.to_brew()
        self.tap(SOUR, WEAK)
        self.assertTrue(wait_for(lambda: self.ask("list")["pending"] is None))
        self.assertEqual([], self.drink()["log"])  # the machine was cold, so it learns nothing
        self.assertEqual("sour", sim.request("history:notes:get", id="0")["notes"]["balanceTaste"])

    def test_adjusting_on_the_machine_changes_the_recipe_and_not_the_profile(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.tap(SETTINGS, WARMER, SAVE)
        self.assertTrue(wait_for(lambda: self.drink()["temperature"] == 0))
        self.assertEqual(36, self.drink()["yield"])
        self.assertEqual(93, sim.request("profiles:load", id=self.profile["id"])["profile"]["temperature"])
        self.assertEqual(self.espresso, self.ask("list")["active"])
        self.tap(SETTINGS, WARMER, SAVE_AS_NEW)
        self.assertTrue(wait_for(lambda: self.ask("list")["active"] is None))
        self.assertEqual(4, len(sim.request("profiles:list")["profiles"]))
        self.assertEqual(0, self.drink()["temperature"])

    def test_the_beans_stay_until_another_profile_is_chosen(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        sim.restart()
        self.assertEqual(self.espresso, self.ask("list")["active"])
        self.to_brew()
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 92))
        sim.request("profiles:select", id="flush")  # cleaning is not choosing another profile
        self.assertEqual(self.espresso, self.ask("list")["active"])
        sim.request("profiles:select", id=self.profile["id"])
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 92))
        self.ask("select", bean="", drink="")
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 93))
        self.ask("select", **self.espresso)
        self.ask("delete", id=self.bean)
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 93))
        self.assertIsNone(self.ask("list")["active"])

    def test_removing_the_drink_in_use_loads_the_profile_as_it_was(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 92))
        bean = self.ask("list")["beans"][0]
        self.assertIsNone(self.ask("save", beans={**bean, "drinks": bean["drinks"][1:]})["active"])
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 93))

    def test_a_review_keeps_what_was_not_saved_yet(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 92))
        sim.state({"tp": "req:raise-temp"})
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 93))
        self.shot()
        self.ask("review", shot=0, taste="balanced", strength="balanced")
        old = self.ask("save", beans={**self.ask("list")["beans"][0], "id": "", "archived": True})["id"]
        self.ask("save", beans={**next(b for b in self.ask("list")["beans"] if b["id"] == old), "name": "Old"})
        time.sleep(1)
        self.assertEqual(93, sim.state()["target"])

    def test_the_brew_screen_shows_the_cleaning_profile(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        sim.request("profiles:select", id="flush")
        time.sleep(1.5)
        with_beans = sim.pixels(*PROFILE_NAME)
        self.ask("select", bean="", drink="")
        time.sleep(1.5)
        self.assertEqual(sim.pixels(*PROFILE_NAME), with_beans)

    def test_the_bags_move_along_to_a_new_sd_card(self):
        sim = self.simulator()
        sim.stop()
        sim.start(GAGGIMATE_SIM_SD="1")
        self.assertEqual(["Peru"], [bean["name"] for bean in self.ask("list")["beans"]])

    def test_a_review_counts_at_once_when_its_notes_cannot_be_written(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        self.to_brew()
        self.shot()
        os.chmod(os.path.join(sim.folder, "sim_data/littlefs/h/000000.json"), 0o444)
        self.assertIn("error", sim.request("beans:review", shot=0, taste="sour", strength="strong"))  # more in the cup
        self.assertEqual(39, self.drink()["yield"])
        self.assertTrue(wait_for(lambda: sim.state()["weight"] == 39))
        # It can be done again, but teaches the machine only once
        self.assertEqual(0, self.ask("list")["pending"]["shot"])
        os.chmod(os.path.join(sim.folder, "sim_data/littlefs/h/000000.json"), 0o644)
        self.assertTrue(self.ask("review", shot=0, taste="sour", strength="strong")["result"]["outdated"])
        self.assertIsNone(self.ask("list")["pending"])
        self.assertEqual(39, self.drink()["yield"])

    def test_a_removed_weight_does_not_empty_the_recipe(self):
        sim = self.simulator()
        self.ask("select", **self.espresso)
        sim.key("3")  # a scale, or there is no weight to remove
        self.to_brew()
        self.tap(SETTINGS_WITH_SCALE, WARMER, NO_WEIGHT, SAVE)
        self.assertTrue(wait_for(lambda: self.drink()["temperature"] == 0))
        self.assertEqual(36, self.drink()["yield"])

    def test_a_weighed_dose_is_not_a_changed_recipe(self):
        sim = self.simulator(smartDoseActive="on")
        phase = {"name": "Brew", "phase": "brew", "valve": 1, "duration": 30, "pump": 100}
        phase["targets"] = [{"type": "ratio", "operator": "gte", "value": 2}]
        profile = {"id": "ratio", "label": "Ratio", "type": "pro", "temperature": 93, "phases": [phase]}
        sim.request("profiles:save", profile=profile)
        bean = self.ask("list")["beans"][0]
        bean["drinks"][0]["profileId"] = "ratio"
        self.ask("save", beans=bean)
        self.ask("select", **self.espresso)
        self.to_brew()
        self.assertTrue(sim.request("smart-dose:adjust", direction=1)["ok"])  # 18.5 g in, so 37 g out
        self.shot()
        self.assertFalse(self.ask("review", shot=0, taste="balanced", strength="weak")["result"]["outdated"])
        self.assertEqual(33, self.drink()["yield"])


if __name__ == "__main__":
    unittest.main()
