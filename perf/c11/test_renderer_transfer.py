"""Costs here are invented. They exercise the arithmetic and the refusals, not either renderer."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

from . import renderer_transfer as rt

SIZES = ("1080", "2160")
CORE = "core-16x26"
CLOCK = "fps_with_session"
TUNING = {"a": (100, 40), "b": (200, 50), "c": (300, 280), "d": (150, 150)}
OTHERS = {"e": (120, 60), "f": (400, 100), "g": (90, 90)}


def videos(shots):
    return {k: dict(frames=n, runs=runs, package=f"p-{k}") for k, (n, runs) in shots.items()}


def summary(shots, today, core, *, blocks=2, build="p", whole=True):
    """`today` and `core`: seconds from (positions, runs) at a size."""
    report = dict(whole=whole, cpus=16, shots={}, sizes={})
    for name, (n, runs) in shots.items():
        report["shots"][name] = dict(frames=n, runs=runs, package=f"{build}-{name}", fps=30)
    for size in SIZES:
        rows = {}
        for name, (n, runs) in shots.items():
            def row(seconds):
                samples = [{clock: n/(seconds*(1 + 0.01*i)) for clock in rt.CLOCKS} for i in range(blocks)]
                return dict(samples=samples, load=dict(encoder_percent=50, gpu_percent=60))
            rows[name] = {"reuse": row(today(n, runs, size)), CORE: row(core(n, runs, size))}
        report["sizes"][size] = dict(rows=rows)
    return report


def linear(per_position, per_run):
    return lambda n, runs, size: (n*per_position + runs*per_run)*(4 if size == "2160" else 1)


class Forecast(unittest.TestCase):
    def setUp(self):
        self.today, self.core = linear(.001, .010), linear(.002, .003)
        self.tuning = summary(TUNING, self.today, self.core)
        self.frozen = rt.forecast(self.tuning, videos(OTHERS), CLOCK)

    def test_two_costs_recover_a_renderer_that_has_two_costs(self):
        got = self.frozen["sizes"]["1080"]["e"]["two_costs"]
        self.assertAlmostEqual(got["today"], self.today(120, 60, "1080")*1.005, places=9)
        self.assertAlmostEqual(got["core"], self.core(120, 60, "1080")*1.005, places=9)

    def test_costs_are_never_negative(self):
        odd = summary(TUNING, linear(.004, 0), lambda n, runs, size: .01*n - .002*runs)
        for costs in rt.forecast(odd, videos(OTHERS), CLOCK)["costs"]["1080"].values():
            self.assertTrue(all(c >= 0 for c in costs["two_costs"]))

    def test_the_one_ratio_forecast_uses_total_time(self):
        rows = [(self.today(n, r, "1080"), self.core(n, r, "1080")) for n, r in TUNING.values()]
        self.assertAlmostEqual(self.frozen["tuning_speedup"]["1080"], sum(t for t, _ in rows)/sum(c for _, c in rows))

    def test_a_shot_used_for_tuning_cannot_be_forecast(self):
        with self.assertRaisesRegex(ValueError, "tuned"):
            rt.forecast(self.tuning, videos({"a": (100, 40)}), CLOCK)

    def test_part_of_a_video_is_not_a_forecast_input(self):
        with self.assertRaisesRegex(ValueError, "whole"):
            rt.forecast(summary(TUNING, self.today, self.core, whole=False), videos(OTHERS), CLOCK)


class Score(unittest.TestCase):
    def setUp(self):
        self.today, self.core = linear(.001, .010), linear(.002, .003)
        self.frozen = rt.forecast(summary(TUNING, self.today, self.core), videos(OTHERS), CLOCK)
        self.origins = {"e": "one", "f": "one", "g": "two"}

    def score(self, got, frozen=None, failed=()):
        return rt.score(frozen or self.frozen, got, self.origins, failed)

    def test_a_perfect_transfer(self):
        got = self.score(summary(OTHERS, self.today, self.core))["1080"]
        self.assertAlmostEqual(got["forecasts"]["two_costs"]["time_error"], 0)
        self.assertEqual(got["forecasts"]["two_costs"]["wrong_winner"], [])
        self.assertEqual((got["shots"]["e"]["winner"], got["origins"]), ("core", 2))

    def test_total_speedup_weighs_time_not_shots(self):
        got = self.score(summary(OTHERS, self.today, self.core))["1080"]
        t = sum(self.today(*OTHERS[s], "1080") for s in OTHERS)
        c = sum(self.core(*OTHERS[s], "1080") for s in OTHERS)
        self.assertAlmostEqual(got["speedup"], t/c)

    def test_a_shot_that_got_slower_is_named_and_charged(self):
        def slow(n, runs, size):
            return self.today(n, runs, size)*1.5 if n == 90 else self.core(n, runs, size)
        got = self.score(summary(OTHERS, self.today, slow))["1080"]
        self.assertEqual(got["slower"], ["g"])
        self.assertEqual(got["forecasts"]["one_ratio"]["wrong_winner"], ["g"])
        self.assertAlmostEqual(got["forecasts"]["one_ratio"]["extra_seconds"], .5*self.today(90, 90, "1080")*1.005)

    def test_blocks_that_disagree_leave_the_winner_open(self):
        report = summary(OTHERS, self.today, self.today)
        report["sizes"]["1080"]["rows"]["e"][CORE]["samples"] = [dict(fps_with_session=1000), dict(fps_with_session=1)]
        self.assertIsNone(self.score(report)["1080"]["shots"]["e"]["winner"])

    def test_refusals(self):
        good = summary(OTHERS, self.today, self.core)
        missing = copy.deepcopy(good)
        del missing["sizes"]["1080"]["rows"]["g"], missing["shots"]["g"]
        with self.assertRaisesRegex(ValueError, "every forecast shot"):
            self.score(missing)
        other = copy.deepcopy(good)
        other["shots"]["e"]["runs"] = 61
        with self.assertRaisesRegex(ValueError, "another timeline"):
            self.score(other)
        with self.assertRaisesRegex(ValueError, "another timeline"):
            self.score(summary(OTHERS, self.today, self.core, build="q"))
        changed = json.loads(json.dumps(self.frozen))
        changed["sizes"]["1080"]["e"]["one_ratio"]["core"] *= 2
        with self.assertRaisesRegex(ValueError, "after it was frozen"):
            self.score(good, changed)


    def test_a_failed_shot_is_named_and_not_scored(self):
        report = summary({k: OTHERS[k] for k in "ef"}, self.today, self.core)
        got = self.score(report, failed=("g",))["1080"]
        self.assertEqual((got["failed"], set(got["shots"]), got["origins"]), (["g"], {"e", "f"}, 1))
        with self.assertRaisesRegex(ValueError, "every forecast shot"):
            self.score(report, failed=("e", "g"))


class Sitting(unittest.TestCase):
    """The run in parts, with a stand-in for encoded.py."""
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.out = Path(tmp.name)/"out"
        self.out.mkdir()
        self.today, self.core = linear(.001, .010), linear(.002, .003)
        self.calls, self.broken = [], set()
        self.shots = dict(tuning={k: dict(project=k) for k in TUNING}, untouched={k: dict(project=k) for k in OTHERS})
        self.inputs = dict(tuning=videos(TUNING), untouched=videos(OTHERS))

    def run_part(self, shot, folder):
        self.calls.append(shot)
        folder.mkdir()
        (folder/"big.mp4").write_bytes(b"x")
        if shot in self.broken:
            return "no picture"
        report = summary({shot: {**TUNING, **OTHERS}[shot]}, self.today, self.core)
        (folder/"summary.json").write_text(json.dumps(report))

    def sit(self, **conditions):
        return rt.sitting(self.out, self.shots, self.inputs, self.run_part, dict(dict(boot="one", blocks=4, sizes=[]), **conditions))

    def test_forecast_is_written_before_any_other_shot_runs(self):
        seen = []
        inner = self.run_part
        self.run_part = lambda shot, folder: (seen.append((shot, (self.out/"forecast.json").exists())), inner(shot, folder))[1]
        got = self.sit()
        self.assertEqual(seen, [(s, False) for s in TUNING] + [(s, True) for s in OTHERS])
        self.assertEqual(got[CLOCK]["1080"]["speedup"] > 1, True)
        self.assertFalse(list(self.out.rglob("*.mp4")))

    def test_a_dropped_run_goes_on_with_the_parts_it_lacks(self):
        whole = self.sit()
        self.calls.clear()
        (self.out/"untouched/f/part.json").unlink()
        self.assertEqual(self.sit(), whole)
        self.assertEqual(self.calls, ["f"])
        self.assertEqual(self.sit(), whole)  # the answer was written but never seen

    def test_other_conditions_cannot_continue_it(self):
        self.sit()
        for other in (dict(boot="two"), dict(blocks=2), dict(sizes=["1080x1080"])):
            with self.assertRaisesRegex(ValueError, "another boot, size or number of blocks"):
                self.sit(**other)

    def test_an_interrupted_part_is_not_a_failure(self):
        inner, self.run_part = self.run_part, lambda shot, folder: (_ for _ in ()).throw(RuntimeError("killed"))
        with self.assertRaisesRegex(RuntimeError, "killed"):
            self.sit()
        self.run_part = inner
        self.assertGreater(self.sit()[CLOCK]["1080"]["speedup"], 1)

    def test_tuned_packages_must_be_the_checked_ones(self):
        self.inputs["tuning"]["b"]["package"] = "other"
        with self.assertRaisesRegex(ValueError, "tuned packages"):
            self.sit()
        self.assertFalse((self.out/"forecast.json").exists())

    def test_nothing_to_score(self):
        self.broken = set(OTHERS)
        with self.assertRaisesRegex(ValueError, "every shot failed: e, f, g"):
            self.sit()

    def test_failures(self):
        self.broken = {"g"}
        self.assertEqual(self.sit()[CLOCK]["1080"]["failed"], ["g"])
        self.assertEqual(json.loads((self.out/"untouched/g/part.json").read_text())["failure"], "no picture")

    def test_a_tuned_shot_must_not_fail(self):
        self.broken = {"b"}
        with self.assertRaisesRegex(ValueError, "tuned shot failed: b"):
            self.sit()
        self.assertFalse(set(self.calls) & OTHERS.keys())


class Outcome(unittest.TestCase):
    """What a finished encoded.py means."""
    def test_rejection_and_interruption(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            self.assertIsNone(rt.outcome(0, "complete", folder))
            self.assertEqual(rt.outcome(1, "Traceback\nValueError: 34 dB\n", folder), "ValueError: 34 dB")
            self.assertEqual(rt.outcome(1, "", folder), "exit 1")
            for code, where in ((-9, folder), (1, folder/"never made")):
                with self.assertRaisesRegex(RuntimeError, "did not run"):
                    rt.outcome(code, "2160 block 1 done", where)


class Panel(unittest.TestCase):
    def test_tuning_and_untouched_shots_share_no_source(self):
        panel = rt.panel()
        origins = {k: {s["project"] for s in panel[k].values()} for k in ("tuning", "untouched")}
        self.assertEqual((len(panel["tuning"]), len(panel["untouched"])), (4, 17))
        self.assertFalse(origins["tuning"] & origins["untouched"])
        self.assertFalse({s["split"] for part in panel.values() for s in part.values()} - {"development"})


if __name__ == "__main__":
    unittest.main()
