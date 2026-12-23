"""Dimming, standby and errors on the screen."""

import time
import unittest

from simulator import AMOLED, BREW, CENTER, STANDBY, START_BUTTON, Simulator, wait_for

FULL, ERROR = 16, 8
IDLE = 4 if AMOLED else FULL  # only AMOLED panels dim when idle


class ScreenTest(unittest.TestCase):
    def simulator(self, start=None, **settings):
        sim = Simulator({"standbyBrightness": 0, "idleBrightness": 4, "standbyTimeout": 900, **settings}, **(start or {}))
        self.addCleanup(sim.close)
        return sim

    def to_brew(self, sim):
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))

    def test_first_touch_lights_standby_and_the_next_wakes_the_machine(self):
        sim = self.simulator(standbyBrightnessTimeout=4, idleBrightnessTimeout=0)
        self.assertEqual(0, sim.wait_for_brightness(0))
        sim.tap()
        self.assertEqual(FULL, sim.wait_for_brightness(FULL))
        self.assertEqual(STANDBY, sim.mode())
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))

    def test_an_empty_standby_timeout_still_leaves_time_for_two_touches(self):
        sim = self.simulator(standbyBrightnessTimeout="", idleBrightnessTimeout=0)
        self.assertEqual(0, sim.wait_for_brightness(0))
        sim.tap()
        time.sleep(0.5)
        sim.tap()
        self.assertTrue(wait_for(lambda: sim.mode() == BREW))

    def test_touch_on_a_dimmed_brew_screen_does_not_start_a_shot(self):
        sim = self.simulator(idleBrightnessTimeout=5)
        self.to_brew(sim)
        time.sleep(6)
        self.assertEqual(IDLE, sim.brightness())
        sim.tap(START_BUTTON)
        self.assertEqual(FULL, sim.wait_for_brightness(FULL))
        time.sleep(0.5)
        if AMOLED:
            self.assertFalse(sim.active())
            sim.tap(START_BUTTON)
        self.assertTrue(wait_for(sim.active))

    def test_touch_acts_at_once_when_idle_is_not_darker(self):
        sim = self.simulator(mainBrightness=4, idleBrightnessTimeout=4)
        self.to_brew(sim)
        time.sleep(5)
        sim.tap(START_BUTTON)
        self.assertTrue(wait_for(sim.active))

    def test_screen_stays_lit_during_a_shot(self):
        sim = self.simulator(idleBrightnessTimeout=4)
        self.to_brew(sim)
        sim.key("1", 1)
        self.assertTrue(wait_for(sim.active))
        changes = len(sim.brightness_changes())
        time.sleep(6)
        self.assertEqual([], sim.brightness_changes()[changes:])
        sim.key("1", 0)
        self.assertEqual(IDLE, sim.wait_for_brightness(IDLE))

    def test_automatic_standby_does_not_light_the_screen_again(self):
        sim = self.simulator(standbyBrightnessTimeout=4, idleBrightnessTimeout=4)
        self.to_brew(sim)
        sim.post(standbyTimeout=8)
        self.assertEqual(0, sim.wait_for_brightness(0, 25))
        self.assertEqual([IDLE, 0] if AMOLED else [0], sim.brightness_changes())

    def test_an_error_is_red_and_never_black(self):
        sim = self.simulator(standbyBrightnessTimeout=4)
        self.assertEqual((0, 0), sim.red_pixels())
        self.assertEqual(0, sim.wait_for_brightness(0))
        sim.key("e")
        self.assertEqual(FULL, sim.wait_for_brightness(FULL))
        self.assertEqual(ERROR, sim.wait_for_brightness(ERROR))
        sign, message = sim.red_pixels()
        self.assertGreater(sign, 400)
        self.assertGreater(message, 150)

    def test_waiting_for_the_controller_goes_black_and_a_touch_lights_it(self):
        sim = self.simulator({"GAGGIMATE_SIM_NO_CONTROLLER": "1"}, standbyBrightnessTimeout=4)
        self.assertEqual(0, sim.wait_for_brightness(0))
        sim.tap(CENTER)
        self.assertEqual(FULL, sim.wait_for_brightness(FULL))
        self.assertEqual(0, sim.wait_for_brightness(0))


if __name__ == "__main__":
    unittest.main()
