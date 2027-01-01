"""What must not happen to a running machine: lost links, updates and restarts at the wrong moment, and lost Wi-Fi."""

import json
import time
import unittest
from datetime import datetime, timedelta
from zoneinfo import ZoneInfo

from simulator import BREW, GRIND, STANDBY, STEAM, START_BUTTON, WATER, Simulator, wait_for
from test_storage import shots

BUSY, OK = 409, 200
UPDATE_FAILED = 5
AUTOTUNE = {"tp": "req:autotune-start", "samples": 4}


class MachineTest(unittest.TestCase):
    def simulator(self, settings=None, **env):
        sim = Simulator({"idleBrightnessTimeout": 0, "standbyTimeout": 900, **(settings or {})}, **env)
        self.addCleanup(sim.close)
        return sim

    def with_running_shot(self):
        sim = self.simulator()
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))
        sim.tap(START_BUTTON)
        self.assertTrue(wait_for(sim.active))
        return sim

    def assertRestarts(self, sim):
        """The simulator quits where the device restarts."""
        self.assertEqual(OK, sim.post(restart=1))
        self.assertTrue(wait_for(lambda: not sim.running()))

    def test_a_shot_does_not_go_on_after_a_lost_link(self):
        sim = self.with_running_shot()
        sim.key("c")
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY))
        sim.key("c")
        time.sleep(2)
        self.assertEqual((STANDBY, False), (sim.mode(), sim.active()))

    def test_a_shot_ends_on_time_when_the_scale_drops_out(self):
        sim = self.simulator()
        phase = {"name": "Brew", "phase": "brew", "valve": 1, "duration": 9, "pump": 100}
        phase["targets"] = [{"type": "volumetric", "operator": "gte", "value": 36}]
        profile = {"id": "weight", "label": "By weight", "type": "standard", "temperature": 93, "phases": [phase]}
        sim.request("profiles:save", profile=profile)
        sim.request("profiles:select", id="weight")
        sim.key("3")
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))
        time.sleep(1)
        sim.tap(START_BUTTON)
        self.assertTrue(wait_for(sim.active))
        time.sleep(11)
        self.assertTrue(sim.active())  # an empty cup on a working scale: the weight decides, not the time
        sim.key("0")
        self.assertTrue(wait_for(lambda: not sim.active(), 8))

    def system(self, sim):
        """The message on the standby screen; not every status message has it."""
        return wait_for(lambda: sim.state({"tp": "req:none"}).get("system"))

    def test_a_loose_thermometer_switches_the_heater_off_until_a_restart(self):
        sim = self.simulator()
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertTrue(wait_for(lambda: sim.state()["temperature"] > 85, 60))
        sim.key("l")
        time.sleep(20)
        self.assertEqual((BREW, "ready"), (sim.mode(), self.system(sim)["s"]))
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY, 20))
        system = self.system(sim)
        self.assertEqual(("error", "Not heating up, check sensor"), (system["s"], system["m"]))
        self.assertGreater(sim.red_pixels()[0], 400)
        sim.key("l")  # putting it back is not enough: nobody has checked it
        for mode in (BREW, STEAM, WATER):
            sim.state({"tp": "req:change-mode", "mode": mode})
            time.sleep(1.5)
            state = sim.state()
            self.assertEqual((STANDBY, 0), (state["mode"], state["target"]))
        sim.key("c")  # and a new connection does not clear it either
        time.sleep(1)
        sim.key("c")
        time.sleep(2)
        self.assertEqual("error", self.system(sim)["s"])
        sim.restart()
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))
        self.assertEqual(93, sim.state()["target"])

    def test_saving_settings_during_a_shot_keeps_the_profile_temperature(self):
        sim = self.simulator()
        phase = {"name": "Cool", "phase": "brew", "valve": 1, "duration": 30, "pump": 100, "temperature": 80}
        profile = {"id": "cool", "label": "Cool", "type": "pro", "temperature": 93, "phases": [phase]}
        sim.request("profiles:save", profile=profile)
        sim.request("profiles:select", id="cool")
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertEqual(93, sim.state()["target"])
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(wait_for(lambda: sim.state()["target"] == 80))
        sim.post(mainBrightness=9)
        self.assertEqual(80, sim.state()["target"])
        sim.state({"tp": "req:process:deactivate"})
        self.assertEqual(93, sim.state()["target"])

    def after_steaming(self, **settings):
        sim = self.simulator(settings)
        self.steam(sim)
        return sim

    def steam(self, sim):
        sim.state({"tp": "req:change-mode", "mode": STEAM})
        self.assertTrue(wait_for(lambda: sim.state()["temperature"] > 140, 60))
        self.assertFalse(sim.state({"tp": "req:none"})["flushCools"])
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertTrue(wait_for(lambda: sim.mode() == BREW and not sim.active()))

    def flush(self, sim):
        """Flushes until it is over; returns the name and length of the flush."""
        sim.request("flush:start")
        process = sim.state()["process"]
        self.assertTrue(wait_for(lambda: not sim.active(), 40))
        return process["l"], process["pt"] / 1000

    def test_a_flush_after_steaming_cools_the_boiler_and_learns(self):
        sim = self.after_steaming()
        sim.key("g")  # with coffee in the group it learns nothing
        start = json.loads(sim.get("/api/settings"))["coolingTime"]
        self.assertTrue(sim.state({"tp": "req:none"})["flushCools"])
        name, seconds = self.flush(sim)
        self.assertEqual("Cooling", name)
        self.assertTrue(8 < seconds < 20, seconds)
        landed = sim.state()["temperature"]
        self.assertTrue(93 < landed < 125, landed)  # this boiler holds more heat than the first guess
        with self.subTest("the thermometer still has to catch up"):
            self.assertFalse(sim.state({"tp": "req:none"})["flushCools"])
        read = lambda: json.loads(sim.get("/api/settings"))["coolingTime"]
        self.assertTrue(wait_for(lambda: read() > start + 2, 40))
        with self.subTest("the next one is longer and ends closer to the brew temperature"):
            self.steam(sim)
            name, longer = self.flush(sim)
            self.assertEqual("Cooling", name)
            self.assertGreater(longer, seconds + 1)
            self.assertTrue(91 < sim.state()["temperature"] < landed - 2)
        self.assertEqual([], shots(sim))  # it is no coffee

    def test_a_flush_keeps_its_own_length(self):
        with self.subTest("at brew temperature"):
            sim = self.simulator()
            sim.state({"tp": "req:change-mode", "mode": BREW})
            self.assertTrue(wait_for(lambda: sim.state()["temperature"] > 90, 60))
            self.assertFalse(sim.state({"tp": "req:none"})["flushCools"])
            self.assertEqual(("Flush", 5), self.flush(sim))
        with self.subTest("cooling switched off"):
            sim = self.after_steaming(coolingFlush=0)
            self.assertFalse(sim.state({"tp": "req:none"})["flushCools"])
            self.assertEqual(("Flush", 5), self.flush(sim))

    def test_a_cooling_flush_can_be_stopped(self):
        sim = self.after_steaming()
        start = json.loads(sim.get("/api/settings"))["coolingTime"]
        sim.request("flush:start")
        self.assertTrue(wait_for(sim.active))
        time.sleep(2)
        sim.state({"tp": "req:process:deactivate"})
        self.assertFalse(sim.active())
        self.assertFalse(sim.state({"tp": "req:none"})["flushCools"])  # the thermometer still has to catch up
        self.assertTrue(wait_for(lambda: sim.state({"tp": "req:none"})["flushCools"], 40))  # still hot
        self.assertEqual(start, json.loads(sim.get("/api/settings"))["coolingTime"])

    def status(self, sim):
        return sim.state({"tp": "req:none"})

    def warming_up(self, minutes, **settings):
        """A cold machine that was just switched on."""
        sim = self.simulator({"warmupBoost": minutes, **settings})
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertTrue(wait_for(lambda: self.status(sim)["warmupMinutes"] == minutes))
        return sim

    def test_a_cold_machine_first_gets_hotter_and_a_flush_cools_it(self):
        sim = self.warming_up(1)
        self.assertTrue(wait_for(lambda: sim.state()["temperature"] > 105, 80))
        self.assertEqual(93, sim.state()["target"])  # the profile keeps its temperature
        self.assertEqual(1, self.status(sim)["warmupMinutes"])
        sim.state({"tp": "req:change-mode", "mode": GRIND})  # the coffee can be ground in the meantime
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertEqual(1, self.status(sim)["warmupMinutes"])
        self.assertTrue(wait_for(lambda: self.status(sim)["warmupMinutes"] == 0, 70))
        self.assertTrue(self.status(sim)["flushCools"])
        self.assertTrue(self.status(sim)["tooHot"])
        with self.subTest("a shot still has to be confirmed"):
            sim.state({"tp": "req:process:activate"})
            self.assertFalse(sim.active())
            sim.state({"tp": "req:brew:confirm:cancel"})
        sim.key("g")
        self.assertEqual("Cooling", self.flush(sim)[0])
        self.assertFalse(self.status(sim)["tooHot"])
        landed = sim.state()["temperature"]
        self.assertTrue(91 < landed < 104, landed)
        with self.subTest("a warm machine does not start it again"):
            sim.state({"tp": "req:change-mode", "mode": STANDBY})
            sim.state({"tp": "req:change-mode", "mode": BREW})
            time.sleep(1)
            self.assertEqual(0, self.status(sim)["warmupMinutes"])

    def test_who_does_not_want_to_wait_ends_the_warm_up_boost(self):
        with self.subTest("with a flush"):
            sim = self.warming_up(8)
            self.assertTrue(wait_for(lambda: sim.state()["temperature"] > 104, 80))
            self.assertEqual("Cooling", self.flush(sim)[0])
            self.assertEqual(0, self.status(sim)["warmupMinutes"])
        with self.subTest("with steam"):
            sim = self.warming_up(8)
            sim.state({"tp": "req:change-mode", "mode": STEAM})
            sim.state({"tp": "req:change-mode", "mode": BREW})
            self.assertEqual(0, self.status(sim)["warmupMinutes"])
        with self.subTest("with a shot"):
            sim = self.warming_up(8, warnTemperature=0)
            sim.tap(START_BUTTON)
            time.sleep(1)
            self.assertFalse(sim.active())  # it asks first, even when the user ignores the temperature
            sim.state({"tp": "req:process:activate", "ignoreWarnings": True})
            self.assertTrue(wait_for(sim.active))
            self.assertEqual(0, self.status(sim)["warmupMinutes"])

    def test_without_the_setting_a_cold_machine_goes_to_brew_temperature(self):
        sim = self.simulator()
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertTrue(wait_for(lambda: sim.state()["temperature"] > 92, 80))
        self.assertEqual(0, self.status(sim)["warmupMinutes"])
        time.sleep(5)
        self.assertLess(sim.state()["temperature"], 94)

    def selected_profile(self, sim):
        return [p["id"] for p in sim.request("profiles:list")["profiles"] if p["selected"]]

    def test_cleaning_gives_the_coffee_profile_back(self):
        sim = self.simulator({"warnFlush": 2})
        sim.state({"tp": "req:change-mode", "mode": BREW})
        coffee = self.selected_profile(sim)
        for name in ("backflush", "descaling"):
            with self.subTest(name + " refused in the warning"):
                sim.request(f"cleaning:{name}:start")
                self.assertFalse(sim.active())
                sim.state({"tp": "req:brew:confirm:cancel"})
                self.assertTrue(wait_for(lambda: self.selected_profile(sim) == coffee, 3))
        with self.subTest("backflush stopped"):
            sim.request("cleaning:backflush:start")
            sim.state({"tp": "req:process:activate", "ignoreWarnings": True})
            self.assertTrue(wait_for(sim.active))
            self.assertEqual(["flush"], self.selected_profile(sim))
            sim.state({"tp": "req:process:deactivate"})
            self.assertTrue(wait_for(lambda: self.selected_profile(sim) == coffee, 3))
        with self.subTest("question not answered"):
            sim.request("cleaning:backflush:start")
            sim.state({"tp": "req:change-mode", "mode": STANDBY})
            self.assertTrue(wait_for(lambda: self.selected_profile(sim) == coffee, 3))

    def test_the_boiler_stays_cold_with_descaler_in_it(self):
        sim = self.simulator({"warnFlush": 0})
        sim.state({"tp": "req:change-mode", "mode": BREW})
        coffee = self.selected_profile(sim)
        sim.request("cleaning:descaling:start")
        self.assertTrue(wait_for(sim.active))
        sim.state({"tp": "req:process:deactivate"})
        time.sleep(1)
        self.assertEqual(0, sim.state()["target"])
        sim.state({"tp": "req:change-mode", "mode": STANDBY})
        self.assertTrue(wait_for(lambda: self.selected_profile(sim) == coffee, 3))
        # Until the end, with the rinse
        descale = sim.request("profiles:load", id="descale")["profile"]
        descale["phases"] = [{**descale["phases"][0], "duration": 2}]
        sim.request("profiles:save", profile=descale)
        sim.request("cleaning:descaling:start")
        self.assertTrue(wait_for(sim.active))
        self.assertTrue(wait_for(lambda: self.selected_profile(sim) == coffee))

    def test_a_cleaning_profile_chosen_by_hand_stays_selected(self):
        sim = self.simulator({"warnFlush": 0})
        sim.request("profiles:select", id="flush")
        sim.state({"tp": "req:change-mode", "mode": BREW})
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(wait_for(sim.active))
        sim.state({"tp": "req:process:deactivate"})
        time.sleep(1)
        self.assertEqual(["flush"], self.selected_profile(sim))

    def test_saving_another_profile_keeps_the_temperature_set_on_the_machine(self):
        sim = self.simulator()
        sim.state({"tp": "req:change-mode", "mode": BREW})
        before = sim.state()["target"]
        sim.state({"tp": "req:raise-temp"})
        self.assertEqual(before + 1, sim.state()["target"])
        other = sim.request("profiles:load", id="descale")["profile"]
        sim.request("profiles:save", profile=other)
        self.assertEqual(before + 1, sim.state()["target"])

    def test_a_finished_shot_is_gone_after_standby(self):
        sim = self.simulator({"standbyTimeout": 10})
        phase = {"name": "Brew", "phase": "brew", "valve": 1, "duration": 2, "pump": 100}
        sim.request("profiles:save", profile={"id": "short", "label": "Short", "type": "pro", "temperature": 93, "phases": [phase]})
        sim.request("profiles:select", id="short")
        sim.state({"tp": "req:change-mode", "mode": BREW})
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(wait_for(sim.active))
        self.assertTrue(wait_for(lambda: not sim.active()))
        self.assertEqual("Finished", sim.state()["process"]["l"])
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY, 20))
        self.assertNotIn("process", sim.state())
        sim.tap()  # only the standby screen wakes the machine
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))

    def test_the_steam_switch_ends_what_the_brew_switch_started(self):
        for mode in (BREW, WATER):
            with self.subTest(mode=mode):
                sim = self.simulator()
                sim.state({"tp": "req:change-mode", "mode": mode})
                sim.key("1", 1)
                self.assertTrue(wait_for(sim.active))
                sim.key("2", 1)
                self.assertTrue(wait_for(lambda: sim.mode() == STEAM))
                sim.key("1", 0)
                self.assertFalse(sim.active())
                sim.key("2", 0)
                self.assertTrue(wait_for(lambda: sim.mode() == BREW))
                self.assertFalse(sim.active())

    def test_the_steam_switch_keeps_what_a_finished_shot_teaches(self):
        sim = self.simulator({"delayAdjust": "on"})
        phase = {"name": "Brew", "phase": "brew", "valve": 1, "duration": 30, "pump": 100}
        phase["targets"] = [{"type": "volumetric", "operator": "gte", "value": 15}]
        profile = {"id": "weight", "label": "By weight", "type": "standard", "temperature": 93, "phases": [phase]}
        sim.request("profiles:save", profile=profile)
        sim.request("profiles:select", id="weight")
        sim.key("4")
        sim.state({"tp": "req:change-mode", "mode": BREW})
        before = sim.settings()["brewDelay"]
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(wait_for(sim.active))
        time.sleep(3.5)
        sim.key("5")
        self.assertTrue(wait_for(lambda: not sim.active()))
        sim.key("2", 1)
        self.assertTrue(wait_for(lambda: sim.mode() == STEAM))
        self.assertTrue(wait_for(lambda: sim.settings()["brewDelay"] != before))

    def test_no_standby_while_the_screen_is_touched(self):
        sim = self.simulator({"standbyTimeout": 6})
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))
        start = time.time()
        while time.time() - start < 4:
            sim.tap((0.67, 0.53))  # nothing to press there
        time.sleep(3.5)  # too long since the start, but not since the last touch
        self.assertEqual(BREW, sim.mode())
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY, 9))

    def test_a_ratio_target_is_shown_in_grams(self):
        sim = self.simulator()
        phase = {"name": "Brew", "phase": "brew", "valve": 1, "duration": 30, "pump": 100}
        phase["targets"] = [{"type": "ratio", "operator": "gte", "value": 2}]
        profile = {"id": "ratio", "label": "Ratio", "type": "pro", "temperature": 93, "dose": 18, "phases": [phase]}
        sim.request("profiles:save", profile=profile)
        sim.request("profiles:select", id="ratio")
        sim.key("3")
        sim.state({"tp": "req:change-mode", "mode": BREW})
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(wait_for(sim.active))
        progress = sim.state()["process"]
        self.assertEqual(("volumetric", 36), (progress["tt"], progress["pt"]))

    def test_every_mode_has_its_own_temperature_and_standby_has_none(self):
        sim = self.simulator({"targetSteamTemp": 141, "targetWaterTemp": 82})
        self.assertEqual((STANDBY, 0), (sim.mode(), sim.state()["target"]))
        for mode, temperature in ((STEAM, 141), (WATER, 82), (BREW, 93), (STANDBY, 0)):
            sim.state({"tp": "req:change-mode", "mode": mode})
            state = sim.state()
            self.assertEqual((mode, temperature), (state["mode"], state["target"]))

    def test_unused_machine_goes_to_standby(self):
        sim = self.simulator({"standbyTimeout": 5})
        sim.state({"tp": "req:change-mode", "mode": BREW})
        self.assertEqual(BREW, sim.mode())
        self.assertTrue(wait_for(lambda: sim.mode() == STANDBY, 10))
        self.assertEqual(0, sim.state()["target"])

    def test_wakes_up_at_the_chosen_time(self):
        now = datetime.now(ZoneInfo("Europe/Amsterdam"))
        schedules = []
        for minute in range(4):  # starting takes a while
            moment = now + timedelta(minutes=minute)
            only_that_day = "".join("1" if day == moment.weekday() else "0" for day in range(7))
            schedules.append(f"{moment:%H:%M}|{only_that_day}")
        sim = self.simulator(
            {"timezone": "Europe/Amsterdam", "autowakeupEnabled": "true", "autowakeupSchedules": ";".join(schedules)}
        )
        self.assertEqual(STANDBY, sim.mode())
        self.assertTrue(wait_for(lambda: sim.mode() == BREW, 45))  # it looks at the clock every 30 seconds
        time.sleep(3)
        self.assertEqual((BREW, 93), (sim.mode(), sim.state()["target"]))

    def test_going_to_standby_stops_the_shot(self):
        sim = self.with_running_shot()
        sim.state({"tp": "req:change-mode", "mode": STANDBY})
        self.assertEqual((STANDBY, False), (sim.mode(), sim.active()))

    def test_restart_waits_for_the_shot(self):
        sim = self.with_running_shot()
        self.assertEqual(BUSY, sim.post(restart=1))
        self.assertTrue(sim.running() and sim.active())
        sim.state({"tp": "req:process:deactivate"})
        self.assertTrue(wait_for(lambda: not sim.active()))
        self.assertRestarts(sim)

    def test_a_shot_started_just_before_the_restart_is_finished_first(self):
        sim = self.simulator()
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))
        self.assertEqual(OK, sim.post(restart=1))
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(sim.active())
        time.sleep(3)
        self.assertTrue(sim.running() and sim.active())
        sim.state({"tp": "req:process:deactivate"})
        self.assertTrue(wait_for(lambda: not sim.running()))

    def test_update_is_refused_during_a_shot(self):
        sim = self.with_running_shot()
        self.assertIn(UPDATE_FAILED, sim.state({"tp": "req:ota-start", "cp": "display"})["phases"])
        self.assertTrue(sim.active())

    def test_a_lost_autotune_answer_does_not_block_the_machine(self):
        sim = self.simulator()
        sim.state({**AUTOTUNE, "time": 1})
        started = time.time()
        sim.key("c")
        time.sleep(3)
        sim.key("c")
        self.assertEqual(BUSY, sim.post(restart=1))
        time.sleep(max(0, started + 33 - time.time()))  # the test time plus 30 seconds
        self.assertRestarts(sim)

    def test_an_error_ends_autotune(self):
        sim = self.simulator()
        sim.state({**AUTOTUNE, "time": 120})
        self.assertEqual(BUSY, sim.post(restart=1))
        sim.key("e")
        time.sleep(0.5)
        self.assertRestarts(sim)

    def test_wifi_comes_back_after_a_slow_router(self):
        sim = self.simulator(GAGGIMATE_SIM_WIFI_AFTER="15")
        access_point = sim.settings()["deviceIp"]
        self.assertEqual("4.4.4.1", access_point)
        self.assertTrue(wait_for(lambda: sim.settings()["deviceIp"] != access_point, 75))


if __name__ == "__main__":
    unittest.main()
