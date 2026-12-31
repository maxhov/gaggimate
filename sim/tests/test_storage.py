"""What must still be there tomorrow: settings, profiles and the shot history."""

import os
import resource
import struct
import subprocess
import time
import unittest

from simulator import BREW, Simulator, wait_for

ABORTED, BY_TIME = 7, 5
EXTENDED = 1 << 4  # sample recorded after the pump stopped, while the last drops fall
SETTINGS = {
    "targetSteamTemp": 142,
    "targetWaterTemp": 81,
    "temperatureOffset": "3",
    "pid": "61.500,1.200,240.000,0.000",
    "brewDelay": 750,
    "flushDuration": 7,
    "coolingFlush": False,
    "warmupBoost": 3,
    "mainBrightness": 9,
    "idleBrightness": 2,
    "idleBrightnessTimeout": 45,
    "standbyBrightness": 1,
    "standbyBrightnessTimeout": 90,
    "standbyTimeout": 1200,
    "timezone": "Europe/Amsterdam",
    "mdnsName": "koffie",
    "homeAssistant": True,
    "haIP": "192.0.2.7",
    "haPort": 1884,
    "haTopic": "keuken/koffie",
    "backflushIntervalShots": 33,
}


def phase(name, seconds, **values):
    return {"name": name, "phase": "brew", "valve": 1, "duration": seconds, "pump": 100, **values}


def profile(label="Test", phases=None, **values):
    phases = phases or [phase("Vullen", 3), phase("Zetten", 6)]
    return {"label": label, "type": "pro", "temperature": 91.5, "phases": phases, **values}


def text(raw):
    return raw.split(b"\0")[0].decode()


def shots(sim):
    """The shot history as the web UI reads it."""
    raw = sim.get("/api/history/index.bin")
    if raw is None:
        return []
    magic, _, size, count = struct.unpack_from("<4sHHI", raw)
    assert magic == b"SIDX" and size == 128 and len(raw) == 32 + count * size, raw[:32]
    found = []
    for start in range(32, len(raw), size):
        number, _, duration, volume, rating, flags = struct.unpack_from("<IIIHBB", raw, start)
        found.append(
            {
                "id": number,
                "duration": duration / 1000,
                "volume": volume / 10,
                "rating": rating,
                "complete": bool(flags & 1),
                "deleted": bool(flags & 2),
                "profile": text(raw[start + 48 : start + 96]),
            }
        )
    return found


def recording(sim, number):
    """The recorded graph of a shot; None when there is none."""
    raw = sim.get(f"/api/history/{number:06}.slog")
    if raw is None:
        return None
    count, duration = struct.unpack_from("<II", raw, 16)
    transitions = [struct.unpack_from("<HBB25s", raw, 110 + 29 * i) for i in range(raw[458])]
    samples = [struct.unpack_from("<I4H4h5H", raw, start) for start in range(512, len(raw), 30)]
    return {
        "count": count,
        "duration": duration / 1000,
        "phases": [text(t[3]) for t in transitions],
        "end": raw[459],
        "times": [s[0] / 1000 for s in samples],
        "temperatures": [s[2] / 10 for s in samples],
        "after_end": sum(1 for s in samples if s[12] & EXTENDED),
    }


class StorageTest(unittest.TestCase):
    def simulator(self, **settings):
        sim = Simulator({"idleBrightnessTimeout": 0, "standbyTimeout": 900, **settings})
        self.addCleanup(sim.close)
        return sim

    def save(self, sim, content):
        answer = sim.request("profiles:save", profile=content)
        self.assertNotIn("error", answer)
        return answer["profile"]["id"]

    def profiles(self, sim):
        return {p["id"]: p for p in sim.request("profiles:list")["profiles"]}

    def brew(self, sim, seconds=30):
        """Runs a shot until its profile ends or the time is over."""
        before = len(shots(sim))
        sim.state({"tp": "req:change-mode", "mode": BREW})
        sim.state({"tp": "req:process:activate"})
        self.assertTrue(wait_for(sim.active))
        wait_for(lambda: not sim.active(), seconds)
        sim.state({"tp": "req:process:deactivate"})
        wait_for(lambda: len(shots(sim)) > before and shots(sim)[-1]["complete"], 12)

    def test_settings_survive_a_restart(self):
        sim = self.simulator()
        self.assertEqual(200, sim.post(**{k: int(v) if isinstance(v, bool) else v for k, v in SETTINGS.items()}))
        for moment in ("saved", "after a restart"):
            with self.subTest(moment):
                current = sim.settings()
                self.assertEqual(SETTINGS, {name: current.get(name) for name in SETTINGS})
            sim.restart()

    def test_saving_one_setting_keeps_the_others(self):
        sim = self.simulator()
        before = sim.settings()
        sim.post(mainBrightness=5)
        after = sim.settings()
        changed = {name for name in before if before[name] != after.get(name)}
        self.assertEqual({"mainBrightness"}, changed)

    def test_profile_survives_a_restart(self):
        sim = self.simulator()
        number = self.save(sim, profile("Zondag", dose=18))
        saved = sim.request("profiles:load", id=number)["profile"]
        self.assertEqual(("Zondag", 91.5, 18), (saved["label"], saved["temperature"], saved["dose"]))
        self.assertEqual([("Vullen", 3), ("Zetten", 6)], [(p["name"], p["duration"]) for p in saved["phases"]])
        sim.request("profiles:select", id=number)
        before = self.profiles(sim)
        sim.restart()
        self.assertEqual(before, self.profiles(sim))
        self.assertTrue(self.profiles(sim)[number]["selected"])

    def test_a_power_cut_while_saving_keeps_the_old_profile(self):
        sim = self.simulator()
        number = self.save(sim, profile("Zondag"))
        before = self.profiles(sim)
        time.sleep(2.5)  # settings, which hold the favourites, are written to disk every 2 seconds
        # The simulator is killed as soon as a file grows past this size, which is halfway through the profile.
        limit = os.path.getsize(os.path.join(sim.folder, "log.txt")) + 2000
        resource.prlimit(sim.process.pid, resource.RLIMIT_FSIZE, (limit, limit))
        big = profile("Nieuw", id=number, description="x" * 2 * limit)
        with self.assertRaises(subprocess.CalledProcessError):
            sim.request("profiles:save", profile=big)
        self.assertFalse(sim.running())
        sim.cut_power()
        self.assertEqual(before, self.profiles(sim))

    def test_profile_can_be_changed_and_deleted(self):
        sim = self.simulator()
        others = set(self.profiles(sim))
        number = self.save(sim, profile())
        self.assertEqual(number, self.save(sim, profile("Nieuw", id=number)))
        self.assertEqual("Nieuw", self.profiles(sim)[number]["label"])
        self.assertTrue(self.profiles(sim)[number]["favorite"])
        sim.request("profiles:unfavorite", id=number)
        self.assertFalse(self.profiles(sim)[number]["favorite"])
        order = [number, *sorted(others)]
        sim.state({"tp": "req:profiles:reorder", "order": order})
        self.assertEqual(order, list(self.profiles(sim)))
        self.assertNotIn("error", sim.request("profiles:delete", id=number))
        self.assertEqual(others, set(self.profiles(sim)))

    def test_profile_in_use_is_not_deleted(self):
        sim = self.simulator()
        number = self.save(sim, profile())
        sim.request("profiles:select", id=number)
        self.assertIn("error", sim.request("profiles:delete", id=number))
        self.assertIn(number, self.profiles(sim))

    def test_broken_profile_changes_nothing(self):
        sim = self.simulator()
        before = self.profiles(sim)
        self.assertIn("error", sim.request("profiles:save", profile={"label": "Leeg", "type": "pro", "phases": []}))
        self.assertIn("error", sim.request("profiles:select", id="bestaatniet"))
        self.assertIn("error", sim.request("profiles:load", id="bestaatniet"))
        self.assertEqual(before, self.profiles(sim))

    def test_shot_is_recorded_from_start_to_end(self):
        sim = self.simulator()
        sim.request("profiles:select", id=self.save(sim, profile("Zondag")))
        self.brew(sim)
        shot = shots(sim)[-1]
        self.assertEqual(("Zondag", True, False), (shot["profile"], shot["complete"], shot["deleted"]))
        graph = recording(sim, shot["id"])
        self.assertEqual((["Vullen", "Zetten"], BY_TIME), (graph["phases"], graph["end"]))
        self.assertEqual(graph["count"], len(graph["times"]))
        self.assertGreater(graph["times"][-1], 8.5)
        self.assertEqual(sorted(graph["times"]), graph["times"])
        self.assertLess(max(b - a for a, b in zip(graph["times"], graph["times"][1:])), 1)
        self.assertTrue(all(10 < t < 120 for t in graph["temperatures"]))

        # Notes are kept with the shot, also after a restart.
        notes = {"rating": 4, "doseIn": "18", "doseOut": "36.5", "notes": "Iets te zuur"}
        sim.request("history:notes:save", id=str(shot["id"]), notes=notes)
        sim.restart()
        self.assertEqual({**shot, "rating": 4, "volume": 36.5}, shots(sim)[-1])
        self.assertEqual(notes, sim.request("history:notes:get", id=str(shot["id"]))["notes"])
        self.assertEqual(graph, recording(sim, shot["id"]))

    def test_a_wrong_weight_in_the_notes_can_be_taken_out_again(self):
        sim = self.simulator()
        sim.request("profiles:select", id=self.save(sim, profile()))
        self.brew(sim)
        shot = shots(sim)[-1]
        for dose_out, volume in (("365", 365), ("", shot["volume"])):
            sim.request("history:notes:save", id=str(shot["id"]), notes={"rating": 0, "doseOut": dose_out})
            self.assertEqual(volume, shots(sim)[-1]["volume"])

    def test_stopped_shot_is_recorded_and_can_be_deleted(self):
        sim = self.simulator()
        sim.request("profiles:select", id=self.save(sim, profile(phases=[phase("Lang", 60)])))
        self.brew(sim, 9)
        first = shots(sim)[-1]["id"]
        self.assertEqual(ABORTED, recording(sim, first)["end"])
        self.brew(sim, 9)
        self.assertEqual([first, first + 1], [s["id"] for s in shots(sim)])

        sim.request("history:delete", id=str(first))
        self.assertIsNone(recording(sim, first))
        self.assertIsNotNone(recording(sim, first + 1))
        self.assertEqual([first + 1], [s["id"] for s in shots(sim) if not s["deleted"]])

        sim.request("history:delete-all")
        self.assertTrue(wait_for(lambda: recording(sim, first + 1) is None and not [s for s in shots(sim) if not s["deleted"]]))

    def test_shot_is_not_overwritten_after_a_power_cut(self):
        sim = self.simulator()
        for name in ("Eerste", "Tweede"):
            sim.request("profiles:select", id=self.save(sim, profile(name)))
            self.brew(sim)
            sim.cut_power()
        self.assertEqual(["Eerste", "Tweede"], [s["profile"] for s in shots(sim)])

    def test_last_drops_count_for_the_weight_but_not_for_the_duration(self):
        sim = self.simulator()
        sim.request("profiles:select", id=self.save(sim, profile()))
        sim.key("5")
        for stopped_by_hand in (False, True):
            with self.subTest(stopped_by_hand=stopped_by_hand):
                before = len(shots(sim))
                sim.state({"tp": "req:change-mode", "mode": BREW})
                sim.state({"tp": "req:process:activate"})
                self.assertTrue(wait_for(sim.active))
                sim.key("6")  # 2.5 g more in the cup
                time.sleep(7.5 if stopped_by_hand else 0)
                if stopped_by_hand:
                    sim.state({"tp": "req:process:deactivate"})
                self.assertTrue(wait_for(lambda: len(shots(sim)) > before, 15))
                graph = recording(sim, shots(sim)[-1]["id"])
                self.assertGreater(graph["after_end"], 2)
                brewing = graph["times"][-graph["after_end"] - 1]
                self.assertAlmostEqual(brewing, graph["duration"], delta=0.4)
                self.assertEqual(graph["duration"], shots(sim)[-1]["duration"])

    def test_very_short_shot_is_not_kept(self):
        sim = self.simulator()
        sim.request("profiles:select", id=self.save(sim, profile(phases=[phase("Kort", 2)])))
        self.brew(sim)
        time.sleep(1)
        self.assertEqual([], [s for s in shots(sim) if not s["deleted"]])


if __name__ == "__main__":
    unittest.main()
