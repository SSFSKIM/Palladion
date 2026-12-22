"""CPU-only checks for pairing and the measurement gates. No renderer launch."""
from collections import Counter
from contextlib import redirect_stderr, redirect_stdout
from datetime import datetime
import io
import json
import os
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import time
import unittest
from unittest.mock import patch

import rate


class ViewTrialTest(unittest.TestCase):
    def test_normal_runs_cannot_inherit_a_trial(self):
        with patch.dict(os.environ, PALLADION_VIEW_TRIAL="indexed"):
            self.assertNotIn("PALLADION_VIEW_TRIAL", rate.environment(False, Path("out")))

    def run_trial(self, change=None, height=1080, steps=1, parts=False, legacy=False):
        target = (str(height*16//9), str(height), str(steps))
        self.calls = Counter()

        def render(cmd, *, env, **kwargs):
            binary, _, path, first, count, width, height, steps, mode, *settings = cmd
            if binary.name == "pld-source-legacy":
                self.assertFalse(settings)
                self.assertNotIn("PALLADION_VIEW_TRIAL", env)
                trial = kind = "legacy"
            else:
                kind, pool, slots, queue = settings
                trial = env["PALLADION_VIEW_TRIAL"]
                self.assertEqual((binary.name, first, count, width, height, steps, pool, slots, queue),
                             ("pld-first-3d", "102", "96", *target, "16", "4", "4"))
            self.calls[trial, kind, mode] += 1
            # Only deliveries 33 through 80 are at 10 ms cadence. The first 32 and last 16 are slower.
            times = [20 * (i + 1) for i in range(32)] + [660 + 10*i for i in range(48)] + [1150 + 20*i for i in range(16)]
            row = dict(mode="profile" if mode == "passes" else mode, arm=kind, view_trial=trial,
                       package="p", adapter="gpu", slots=4, workers=16, queue_ms=4, count=96, width=int(width), height=int(height),
                       recycled_views=[int(steps)]*2 if kind == "regions" else [0, 0], recycling_declined="",
                       hash="pixels" if mode == "verify" else "", kept=16, tail="tail", sampled="words",
                       delivered_ns=[t * 1_000_000 for t in times], began_ns=1, elapsed_ns=1_500_000_000,
                       cpu_ns=1_000_000_000, gpu_ns=900_000_000 if mode in ("profile", "passes") else 0,
                       copy_thread=0, copy_cpu_ns=0, copied_frames=16, threads=[], retries=0,
                       driver_allocations=0, driver_frees=0, driver_bytes=0)
            if mode == "passes":
                row["node_ns"] = {"view#1": [2_000_000] * 96}
            if change:
                change(mode, trial, row)
            path.write_text(json.dumps(row))

        with TemporaryDirectory() as tmp:
            out = Path(tmp) / "run"
            argv = ["rate.py", str(out), "--view-trial", "--regions", "--settings", "16x4",
                    "--sizes", str(height), "--steps", str(steps), "--blocks", "1"]
            if parts:
                argv.append("--view-parts")
            if legacy:
                argv.append("--with-legacy")
            with (patch.object(sys, "argv", argv), patch.object(rate, "build_package", return_value="package"),
                  patch.object(rate.subprocess, "run", render), patch.object(rate, "DeviceMemory") as memory,
                  patch.object(rate, "Clocks") as clocks, redirect_stdout(io.StringIO())):
                memory.return_value.__enter__.return_value.bytes.return_value = None
                mhz = dict(low=1000, median=1100, most=1200)
                clocks.return_value.__enter__.return_value.over.return_value = dict(
                    samples=3, core_mhz=mhz, memory_mhz=mhz, watts=50, slowdown_reasons={}, states={"P0": 3})
                rate.main()
            return json.loads((out / "summary.json").read_text())["cases"][f"{height}p-{steps}step"]

    def test_balanced_regions_rates_and_separate_plain_node_timings(self):
        data = self.run_trial()
        trials = {"stock", "opaque", "light", "double", "indexed", "all"}
        self.assertEqual(self.calls, {(arm, kind, mode): n for arm in trials for kind, mode, n in (
            ("regions", "verify", 1), ("regions", "rate", 6), ("regions", "profile", 1),
            ("plain", "verify", 1), ("plain", "passes", 1))})
        self.assertEqual([set(block) for block in data["blocks"]], [trials] * 6)
        self.assertEqual(set(data["paired"]), {f"{a}/stock {k}" for a in trials - {"stock"} for k in ("fps", "steady_fps")})
        self.assertEqual({line["arm"]: (line["first ms"], line["steady fps"]) for line in data["overview"]},
                         dict.fromkeys(trials, (20, 100)))
        for arm in trials:
            row = data["blocks"][0][arm]
            self.assertEqual((row["fps"], row["first_ms"], row["steady_fps"]), (64, 20, 100))
            self.assertEqual(data["profiles"][arm]["gpu_ms_per_frame"], 9.375)
            self.assertEqual(data["nodes"][arm], {"view": 2})
            self.assertEqual(data["node_clocks"][arm]["samples"], 3)

    def test_a_different_full_hash_aborts_before_timing_even_when_tail_and_samples_match(self):
        def change(mode, trial, row):
            if mode == "verify" and trial == "indexed":
                row["hash"] = "changed"
        with self.assertRaisesRegex(ValueError, "indexed"):
            self.run_trial(change)
        self.assertEqual({mode for _, _, mode in self.calls}, {"verify"})

    def test_reject_an_unconfirmed_variant_and_wrong_pixels_in_the_node_run(self):
        for mode, key, bad in (("verify", "hash", ""), ("verify", "view_trial", None), ("rate", "view_trial", "stock"),
                               ("profile", "view_trial", "stock"), ("passes", "view_trial", "stock"),
                               ("passes", "sampled", "wrong")):
            def change(asked, trial, row):
                if asked == mode and trial == "light":
                    row[key] = bad
            with self.subTest(mode=mode, key=key), self.assertRaisesRegex(ValueError, key):
                self.run_trial(change)

    def test_4k_eight_steps_keeps_recycling_and_skips_stored_views(self):
        data = self.run_trial(height=2160, steps=8)
        self.assertFalse(data["nodes"])
        self.assertFalse(any(kind == "plain" for _, kind, _ in self.calls))
        def lose_recycling(mode, arm, row):
            if mode == "verify" and arm == "opaque":
                row["recycled_views"] = [0, 0]
        with self.assertRaisesRegex(ValueError, "recycled"):
            self.run_trial(lose_recycling, 2160, 8)

    def test_legacy_in_same_sitting_but_not_a_loop_variant(self):
        data = self.run_trial(legacy=True)
        self.assertEqual(self.calls["legacy", "legacy", "rate"], 8)
        self.assertEqual(self.calls["raster", "regions", "rate"], 8)
        self.assertIn("legacy", data["nodes"])
        self.assertIn("raster", data["nodes"])
        self.assertIn("legacy/stock steady_fps", data["paired"])

    def test_separate_list_costs(self):
        data = self.run_trial(parts=True)
        self.assertEqual(set(data["nodes"]), {"stock", "nocount", "noread", "notail", "opaque", "all"})

    def test_require_one_setting_and_one_step_count_before_starting(self):
        with TemporaryDirectory() as tmp:
            out = Path(tmp) / "run"
            for flags in ("--steps 1", "--steps 1 --settings 16x4 8x4", "--steps 1 8 --settings 16x4",
                          "--settings 16x4", "--long --steps 1 --settings 16x4"):
                argv = ["rate.py", str(out), "--view-trial", "--regions", *flags.split()]
                with (self.subTest(flags=flags), patch.object(sys, "argv", argv), redirect_stderr(io.StringIO()),
                      self.assertRaises(SystemExit)):
                    rate.main()
                self.assertFalse(out.exists())


class RateTest(unittest.TestCase):
    def test_every_arm_takes_every_place_and_follows_every_other_equally(self):
        self.assertEqual(rate.orders(["legacy", "plain"], 3), [["legacy", "plain"], ["plain", "legacy"]] * 2)
        for n in range(2, 8):
            arms = list("abcdefg"[:n])
            blocks = n if n % 2 == 0 else 2 * n
            rows = rate.orders(arms, blocks)
            with self.subTest(arms=n):
                for i in range(n):
                    self.assertEqual({a: [r[i] for r in rows].count(a) for a in arms}, dict.fromkeys(arms, blocks // n))
                pairs = [p for r in rows for p in zip(r, r[1:])]
                self.assertEqual({pairs.count((a, b)) for a in arms for b in arms if a != b}, {blocks // n})
                self.assertEqual(rate.orders(arms, blocks + 1), rows * 2)

    def test_one_step_leaves_out_the_first_runs_settings(self):
        one, eight = rate.default_settings(1, 1080), rate.default_settings(8, 1080)
        self.assertEqual([s[1:] for s in one], [(4, 4), (16, 4), (16, 10_000)])
        self.assertEqual(eight[0], rate.FIRST_RUN)
        self.assertLess(set(one), set(eight))
        for steps in (1, 8):
            self.assertEqual(max(s[1] for s in rate.default_settings(steps, 2160)), 7)

    def test_a_loop_arm_names_its_settings(self):
        self.assertEqual(rate.loop_arms("regions", [rate.setting(x) for x in ("3x3", "16x8x4", "16x8x900")]),
                         {"regions-3x3": ("regions", 3, 3, 4), "regions-16x8": ("regions", 16, 8, 4),
                          "regions-16x8x900": ("regions", 16, 8, 900)})
        for bad in ("16", "0x4", "4x0", "axb", "4x4x0", "4x4x4x4"):
            with self.subTest(setting=bad), self.assertRaises(ValueError):
                rate.setting(bad)

    def test_cpu_is_charged_to_the_thread_and_the_copy_to_neither(self):
        def threads(**ran):
            return [dict(id=i, name=k.replace("_", " "), ran_ns=v * 1_000_000, queued_ns=0)
                    for i, (k, v) in enumerate(ran.items())]
        loop = dict(count=100, copy_cpu_ns=70_000_000, copy_thread=4,
                    threads=threads(main=1, scheduler=30, pool_1=10, pool_2=20, stream=75, gpu_layer=5))
        cpu = rate.cpu_by_thread(loop)
        self.assertEqual(cpu["busiest"], dict(thread="scheduler", ms_per_frame=.3))
        self.assertEqual({k: cpu[k] for k in ("scheduler", "pool", "pool_busiest", "stream", "gpu_layer_busiest")},
                         dict(scheduler=.3, pool=.3, pool_busiest=.2, stream=.05, gpu_layer_busiest=.05))
        self.assertAlmostEqual(cpu["copy_ms_per_frame"], .7)
        self.assertAlmostEqual(cpu["all_ms_per_frame"], .71)
        # Today's renderer names nothing, and copies on the job's own thread.
        today = rate.cpu_by_thread(dict(count=100, copy_cpu_ns=70_000_000, copy_thread=0, threads=threads(job=170, helper=180)))
        self.assertEqual(today["busiest"], dict(thread="helper", ms_per_frame=1.8))
        self.assertAlmostEqual(today["all_ms_per_frame"], 2.8)
        self.assertNotIn("scheduler", today)
        self.assertIsNone(rate.cpu_by_thread(dict(loop, threads=[])))

    def test_a_node_is_one_whatever_its_number_in_the_graph(self):
        row = dict(node_ns={"engine.composite#0.x": [0, 0, 5], "engine.composite#1.x": [3, 4, 0], "out#2.y": [1, 1, 1]})
        self.assertEqual(rate.node_ns(row), {"engine.composite.x": [3, 4, 5], "out.y": [1, 1, 1]})

    def test_own_validated_stream_only(self):
        reference = {"arm": "legacy", "mode": "verify", "adapter": "gpu", "package": "p",
                     "slots": 3, "workers": 0, "hash": "a", "count": 96, "width": 1920, "height": 1080}
        measured = dict(reference, mode="rate")
        rate.match(reference, measured)
        for key in ("arm", "hash", "package", "adapter", "workers", "slots", "count", "width", "height"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                rate.match(reference, dict(measured, **{key: "changed"}))

    def test_a_run_that_kept_a_tail_is_matched_by_it(self):
        reference = dict(arm="plain", mode="verify", adapter="gpu", package="p", slots=3, workers=3, hash="all", kept=16,
                         tail="t", sampled="s", count=96, width=1920, height=1080)
        rate.match(reference, dict(reference, mode="rate", hash=""))
        for key in ("kept", "tail", "sampled"):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                rate.match(reference, dict(reference, mode="rate", hash="", **{key: "changed"}))

    def test_regions_must_preserve_plain_pixels_before_timing(self):
        plain = dict(package="p", adapter="gpu", hash="new")
        legacy = dict(plain, hash="old")
        refs = dict(legacy=legacy, plain=plain)
        rate.check_references(refs)
        rate.check_references(dict(refs, regions=plain.copy()))
        with self.assertRaisesRegex(ValueError, "regions"):
            rate.check_references(dict(refs, regions=dict(plain, hash="missing tile")))
        with self.assertRaisesRegex(ValueError, "regions-3x3"):
            rate.check_references(dict(refs, **{"regions-3x3": dict(plain, hash="a late thread")}))
        with self.assertRaisesRegex(ValueError, "device"):
            rate.check_references(dict(refs, legacy=dict(legacy, adapter="other")))

    def test_regions_must_recycle_every_view_before_timing(self):
        plain = dict(package="p", adapter="gpu", hash="new", recycled_views=[0, 0])
        good = dict(plain, recycled_views=[8, 8], recycling_declined="")
        rate.check_recycling(dict(plain=plain, regions=good), 8)
        rate.check_recycling(dict(plain=plain), 8)  # an arm that asks for nothing owes nothing
        rate.check_recycling(dict(regions=dict(good, recycled_views=[0, 0])), 1)  # one view: nothing to reuse
        for bad in ([0, 0], [0, 8], [7, 8]):
            with self.subTest(views=bad), self.assertRaisesRegex(ValueError, "stored shared"):
                rate.check_recycling(dict(regions=dict(good, recycled_views=bad,
                                                       recycling_declined="it is stored shared (publish)")), 8)

    def test_memory_is_the_peak_over_the_baseline_or_nothing(self):
        readings = iter([100, 700, 300])
        with rate.DeviceMemory(lambda: next(readings, 200)) as memory:
            memory.done.wait(.5)
        self.assertEqual(memory.bytes(), 600)

        def broken():
            raise OSError("no such tool")
        with rate.DeviceMemory(broken) as memory:
            pass
        self.assertIsNone(memory.bytes())

    def test_clocks_are_those_of_the_measured_stream(self):
        now, wall = time.monotonic_ns(), time.time()
        stamp = lambda s: datetime.fromtimestamp(wall + s).strftime("%Y/%m/%d %H:%M:%S.%f")[:-3]
        # Idle before and after; one sample in the middle where the card had slowed down.
        lines = [f"0, {stamp(at)}, {state}, {core}, {memory}, 2040, 6251, 71.50, 0x4"
                 for at, state, core, memory in ((-5, "P8", 210, 405), (1, "P0", 2040, 6251), (2, "P2", 1200, 6251),
                                                 (3, "P0", 2040, 6251), (9, "P8", 210, 405))]
        def clocks(lines):
            with rate.Clocks([sys.executable, "-c", f"print({chr(10).join(lines)!r})"]) as c:
                c.process.wait(timeout=30)
            return c.over(dict(began_ns=now, elapsed_ns=4_000_000_000))
        self.assertEqual(clocks(lines + ["0, 2026/12"]),
                         dict(samples=3, states=dict(P0=2, P2=1), watts=71.5, slowdown_reasons={"0x4": 3},
                              core_mhz=dict(low=1200, median=2040, most=2040),
                              memory_mhz=dict(low=6251, median=6251, most=6251)))
        self.assertIsNone(clocks(lines + [lines[1].replace("0, ", "1, ", 1)]))  # two GPUs: which one renders?
        with rate.Clocks(["/no/such/tool"]) as absent:
            pass
        self.assertIsNone(absent.over(dict(began_ns=now, elapsed_ns=1)))

    def test_overview_reads_without_a_figure(self):
        sample = dict(cpu_by_thread=None, clocks=None, driver_allocations_per_frame=0., fps=83.2, retries=0)
        line = rate.overview("legacy", dict(hash="h"), [sample] * 3, dict(fps=82., gpu_ms_per_frame=12.2, bracket_fraction=.9))
        self.assertEqual((line["arm"], line["units"], line["fps"], line["GPU busy %"]), ("legacy", None, 83.2, 90.))
        text = rate.table([line, dict(line, arm="regions-16x4", units="1")])
        self.assertEqual(len(text.splitlines()), 3)
        self.assertIn("regions-16x4  1 ", text)

    def test_a_long_job_must_not_slow_down(self):
        # Four samples of the engine's own CPU: the first 500 frames begin and end, then the last 500.
        flat = dict(engine_cpu_ns=[1_000_000, 501_000_000, 9_000_000_000, 9_600_000_000])
        self.assertAlmostEqual(rate.growth(flat)["ratio"], 1.2)
        rate.check_growth({"plain": rate.growth(flat)})
        slow = dict(flat, engine_cpu_ns=[1_000_000, 501_000_000, 9_000_000_000, 9_630_000_000])
        with self.assertRaisesRegex(ValueError, "kept.*1.26"):
            rate.check_growth({"plain": rate.growth(flat), "kept": rate.growth(slow)})
        for broken in ([1, 500, 900, 800], [1, 1, 900, 1000], [1, 500, 400, 1000], [0, 500, 900, 1000]):  # a clock lost between samples
            with self.subTest(clocks=broken), self.assertRaisesRegex(ValueError, "clocks"):
                rate.growth(dict(engine_cpu_ns=broken))

    def test_steady_excludes_fill_and_drain(self):
        # 96 ordered callbacks: 100 ms startup, 10 ms cadence, 1 second drain.
        row = dict(count=96, delivered_ns=[100_000_000 + i * 10_000_000 for i in range(96)],
                   elapsed_ns=2_050_000_000, cpu_ns=1_920_000_000, gpu_ns=0, mode="rate")
        stats = rate.metrics(row)
        self.assertEqual(stats["first_ms"], 100)
        self.assertAlmostEqual(stats["fps"], 96 / 2.05)
        self.assertEqual(stats["steady_fps"], 100)
        self.assertEqual(stats["cpu_ms_per_frame"], 20)
        self.assertNotIn("gpu_ms_per_frame", stats)
        with self.assertRaises(ValueError):
            rate.metrics(dict(row, delivered_ns=row["delivered_ns"][:-1]))
        with self.assertRaises(ValueError):
            rate.metrics(dict(row, mode="profile"))

    def test_pair_by_block_not_by_best_run(self):
        def sample(speed):
            return dict(fps=speed, steady_fps=speed)
        blocks = [dict(legacy=sample(10), plain=sample(12)), dict(plain=sample(8), legacy=sample(8))]
        result = rate.paired(blocks, "legacy")["plain/legacy fps"]
        self.assertEqual(result["ratios"], [1.2, 1.0])
        self.assertAlmostEqual(result["median"], 1.1)
        self.assertAlmostEqual(result["relative_range"], .2/1.1)

    def test_slow_profile_cannot_explain_the_rate(self):
        fast = dict(fps=100, steady_fps=103)
        measured = dict(fps=70, bracket_fraction=.99)
        report = rate.pressure([fast, fast], measured)
        self.assertIn("perturbed", report["interpretation"])
