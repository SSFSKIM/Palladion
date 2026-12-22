"""CPU-only checks for pairing and the measurement gates. No renderer launch."""
from datetime import datetime
import sys
import time
import unittest

import rate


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
        self.assertEqual([s[1:] for s in one], [(4, 4, 1), (16, 4, 1), (16, 10_000, 1)])
        self.assertEqual(eight[0], rate.FIRST_RUN)
        self.assertLess(set(one), set(eight))
        for steps in (1, 8):
            self.assertEqual(max(s[1] for s in rate.default_settings(steps, 2160)), 7)

    def test_a_loop_arm_names_its_settings(self):
        self.assertEqual(rate.loop_arms("regions", [rate.setting(x) for x in ("3x3", "16x8x4", "16x8x900", "16x8x4x0", "16x8x4x1")]),
                         {"regions-3x3": ("regions", 3, 3, 4, 1), "regions-16x8": ("regions", 16, 8, 4, 1),
                          "regions-16x8x900": ("regions", 16, 8, 900, 1), "regions-16x8x4x0": ("regions", 16, 8, 4, 0)})
        for bad in ("16", "0x4", "4x0", "axb", "4x4x0", "4x4x4x-1", "4x4x4x1x1"):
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
        # The stream's thread may have ended before the threads were listed.
        gone = dict(loop, copy_thread=9, copy_thread_cpu_ns=110_000_000, threads=[t for t in loop["threads"] if t["id"] != 4])
        self.assertEqual(rate.cpu_by_thread(gone)["busiest"], dict(thread="stream", ms_per_frame=.4))
        self.assertAlmostEqual(rate.cpu_by_thread(gone)["stream"], .4)
        # Today's renderer names nothing, and copies on the job's own thread.
        today = rate.cpu_by_thread(dict(count=100, copy_cpu_ns=70_000_000, copy_thread=0, threads=threads(job=170, helper=180)))
        self.assertEqual(today["busiest"], dict(thread="helper", ms_per_frame=1.8))
        self.assertAlmostEqual(today["all_ms_per_frame"], 2.8)
        self.assertNotIn("scheduler", today)
        self.assertIsNone(rate.cpu_by_thread(dict(loop, threads=[])))

    def test_a_node_is_one_whatever_its_number_in_the_graph(self):
        row = dict(node_ns={"engine.composite#0.x": [0, 0, 5], "engine.composite#1.x": [3, 4, 0], "out#2.y": [1, 1, 1]})
        self.assertEqual(rate.node_ns(row), {"engine.composite.x": [3, 4, 5], "out.y": [1, 1, 1]})
        self.assertEqual(rate.nodes(row, "node_estimate_ns"), {})  # today's renderer has none
        row["node_estimate_ns"] = {"engine.composite#0.x": [0, 0, 2e6], "engine.composite#1.x": [2e6, 2e6, 0]}
        self.assertEqual(rate.nodes(row, "node_estimate_ns"), {"engine.composite.x": 2})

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
        plain = dict(package="p", adapter="gpu", hash="new", recycled_views=[0, 0], fold_passes=[8, 8], stepwise_recycled=0)
        good = dict(plain, recycled_views=[8, 8], stepwise_recycled=8, recycling_declined="")
        rate.check_recycling(dict(plain=plain, regions=good), 8)
        rate.check_recycling(dict(plain=plain), 8)  # an arm that asks for nothing owes nothing
        rate.check_recycling(dict(regions=dict(good, recycled_views=[0, 0], stepwise_recycled=0)), 1)  # one view: nothing to reuse
        rate.check_recycling(dict(regions=dict(plain, recycling_declined="one batch", fold_passes=[1, 1], stepwise_recycled=None)), 8)  # all in one pass
        rate.check_recycling(dict(regions=dict(plain, recycling_declined="a group of 4", fold_passes=[2, 2])), 8)  # four a pass
        rate.check_recycling(dict(regions=dict(good, recycled_views=[0, 8], fold_passes=[1, 8])), 8)  # each frame one of the two
        for bad in ([0, 0], [0, 8], [7, 8]):
            with self.subTest(views=bad), self.assertRaisesRegex(ValueError, "stored shared"):
                rate.check_recycling(dict(regions=dict(good, recycled_views=bad, stepwise_recycled=bad[0],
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
        lines = [f"0, {stamp(at)}, {state}, {core}, {memory}, 2040, 6251, 71.50, 0x4, {core * 3 // 4}"
                 for at, state, core, memory in ((-5, "P8", 210, 405), (1, "P0", 2040, 6251), (2, "P2", 1200, 6251),
                                                 (3, "P0", 2040, 6251), (9, "P8", 210, 405))]
        def clocks(lines):
            with rate.Clocks([sys.executable, "-c", f"print({chr(10).join(lines)!r})"]) as c:
                c.process.wait(timeout=30)
            return c.over(dict(began_ns=now, elapsed_ns=4_000_000_000))
        self.assertEqual(clocks(lines + ["0, 2026/12"]),
                         dict(samples=3, states=dict(P0=2, P2=1), watts=71.5, slowdown_reasons={"0x4": 3},
                              core_mhz=dict(low=1200, median=2040, most=2040),
                              memory_mhz=dict(low=6251, median=6251, most=6251), video_mhz=dict(low=900, median=1530)))
        self.assertIsNone(clocks(lines + [lines[1].replace("0, ", "1, ", 1)]))  # two GPUs: which one renders?
        with rate.Clocks(["/no/such/tool"]) as absent:
            pass
        self.assertIsNone(absent.over(dict(began_ns=now, elapsed_ns=1)))

    def test_overview_reads_without_a_figure(self):
        sample = dict(cpu_by_thread=None, clocks=None, driver_allocations_per_frame=0., fps=83.2, steady_fps=84., retries=0)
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
        # A window of 16 delivers its first frames in a burst, once the slowest of them is done.
        burst = [160_000_000 + i for i in range(16)]
        stats = rate.metrics(dict(row, delivered_ns=burst + [170_000_000 + i * 10_000_000 for i in range(80)]))
        self.assertAlmostEqual(stats["steady_fps"], 100)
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
