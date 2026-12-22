"""CPU-only checks for whole-video rows. No package build or renderer launch."""
import contextlib
import io
import unittest

import video


def verified(row="draw", **changes):
    drawn = 100 if row == "draw" else 40
    base = dict(arm="legacy", row=row, mode="verify", package="p", adapter="gpu", slots=3, workers=8,
                count=100, width=64, height=36, drawn=drawn, reused=100 - drawn, hash="h", kept=16,
                tail="t", sampled="1", driver_allocations=0, driver_frees=0, driver_bytes=0, retries=0,
                threads=[], elapsed_ns=0, cpu_ns=0, gpu_ns=0, copy_cpu_ns=0, copy_thread=1, delivered_ns=[0] * 100)
    return dict(base, **changes)


# Ten new pictures, 60 held frames, and 30 returns to the first picture between others.
KINDS = ["new"] * 10 + ["held"] * 60 + ["repeat"] * 30


def timed(row, frame_ns=1_000_000, **changes):
    return verified(row, mode="rate", hash="", delivered_ns=[(i + 1) * frame_ns for i in range(100)],
                    elapsed_ns=100 * frame_ns, cpu_ns=50 * frame_ns, **changes)


class VideoTest(unittest.TestCase):
    def test_runs_counts_adjacent_repeats_only(self):
        self.assertEqual(video.runs(["a", "a", "b", "a", "a"]), 3)

    def test_a_frame_is_new_held_or_a_return_to_an_older_one(self):
        self.assertEqual(video.kinds(["a", "a", "b", "a", "a"]), ["new", "held", "new", "repeat", "held"])

    def test_delivery_time_is_split_by_kind_and_adds_up(self):
        row = timed("reuse")
        # The first frame's wait is start-up, not the cost of a new picture.
        gaps = [50] + [4] * 9 + [1] * 60 + [3] * 30
        times = [sum(gaps[:i + 1]) * 1_000_000 for i in range(100)]
        result = video.metrics(dict(row, delivered_ns=times, elapsed_ns=times[-1]), KINDS)["by_kind"]
        self.assertEqual({k: v["frames"] for k, v in result.items()}, dict(new=10, held=60, repeat=30))
        self.assertEqual({k: round(v["ms_per_frame"], 6) for k, v in result.items()}, dict(new=4, held=1, repeat=3))
        self.assertAlmostEqual(sum(v["seconds"] for v in result.values()), .186)
        with self.assertRaises(ValueError):
            video.metrics(row, KINDS[1:])

    def test_every_shot_leads_and_rows_alternate(self):
        blocks = video.schedule(["a", "b", "c", "d"], ["draw", "reuse"], 6)
        self.assertEqual(len(blocks), 6)
        for block in blocks:
            self.assertEqual(len(set(block)), 8)
        self.assertEqual({b[0][0] for b in blocks}, {"a", "b", "c", "d"})
        first = [next(row for shot, row in b if shot == "c") for b in blocks]
        self.assertEqual((first.count("draw"), first.count("reuse")), (3, 3))
        # Whole balanced cycles only: every row leads equally often.
        led = [block[0][1] for block in video.schedule(["a"], list("wxyz"), 6)]
        self.assertEqual({row: led.count(row) for row in "wxyz"}, dict.fromkeys("wxyz", 2))

    def test_references_need_equal_pixels_and_the_expected_draws(self):
        refs = dict(draw=verified("draw"), reuse=verified("reuse"))
        video.check_references(refs, "p", 40)
        for row, change, why in (("reuse", dict(hash="stale"), "pixels"), ("reuse", dict(tail="stale"), "pixels"),
                                 ("reuse", dict(drawn=41, reused=59), "drew"), ("draw", dict(drawn=99, reused=1), "drew"),
                                 ("draw", dict(package="old"), "package"), ("draw", dict(adapter="other"), "device")):
            with self.subTest(row=row, change=change), self.assertRaisesRegex(ValueError, why):
                video.check_references(dict(refs, **{row: dict(refs[row], **change)}), "p", 40)

    def test_the_new_core_may_differ_from_today_but_not_from_itself(self):
        def core(**changes):
            return verified("core", arm="core", drawn=100, reused=0, **{"hash": "other", "overlay": "tier0", **changes})
        refs = {"draw": verified("draw"), "core-3x3": core(), "core-16x8": core(workers=16, slots=8),
                "runs-16x8": dict(core(workers=16, slots=8), drawn=42, reused=58)}
        video.check_core(refs, "p", 40)  # the scene proves two runs fewer than the keys show
        video.check_core({k: v for k, v in refs.items() if k != "draw"}, "p", 40)  # on lavapipe there is no other renderer
        for change, why in ((dict(hash="late"), "settings"), (dict(count=99), "video"), (dict(package="old"), "video"),
                            (dict(adapter="cpu"), "video"), (dict(drawn=99, reused=1), "left out"), (dict(drawn=99), "add up")):
            with self.subTest(change=change), self.assertRaisesRegex(ValueError, why):
                video.check_core(dict(refs, **{"core-16x8": dict(refs["core-16x8"], **change)}), "p", 40)
        for change, why in ((dict(hash="late"), "settings"), (dict(drawn=39, reused=61), "runs of equal frames")):
            with self.subTest(runs=change), self.assertRaisesRegex(ValueError, why):
                video.check_core(dict(refs, **{"runs-16x8": dict(refs["runs-16x8"], **change)}), "p", 40)

    def test_each_function_keeps_its_own_pixels(self):
        def core(overlay, hash):
            return verified("core", arm="core", drawn=100, reused=0, hash=hash, overlay=overlay)
        refs = {"core-3x3": core("tier0", "a"), "core-3x8": core("tier0", "a"),
                "coverage-3x3": core("coverage2d", "b"), "coverage-3x8": core("coverage2d", "b"),
                "coverage-runs-3x8": dict(core("coverage2d", "b"), drawn=42, reused=58)}
        video.check_core(refs, "p", 40)
        for row in ("core-3x8", "coverage-3x8", "coverage-runs-3x8"):
            with self.subTest(row=row), self.assertRaisesRegex(ValueError, "settings"):
                video.check_core(dict(refs, **{row: dict(refs[row], hash="c")}), "p", 40)

    def test_n5_stays_within_the_registered_bound_on_every_frame(self):
        def row(**changes):
            return verified("core", difference=dict(compared=100, frames=90, pixels=5000, largest=14, **changes))
        video.check_coverage(row())
        bad = row()
        bad["difference"]["largest"] = 15
        with self.assertRaisesRegex(ValueError, "15 codes"):
            video.check_coverage(bad)
        # A pixel over the bound stands if N5 is near the finely sampled one there, and every such pixel was sampled.
        named = [[7, 40, [255, 214, 116], [255, 207, 94]]]
        over = dict(compared=100, frames=90, pixels=5000, largest=22, pixels_by_15_or_more=1, named=named)
        near, far = [[7, 40, [255., 213.9, 117.4]]], [[7, 40, [255., 207., 94.]]]
        with contextlib.redirect_stdout(io.StringIO()):
            video.check_coverage(verified("core", difference=dict(over, exact=near)))
            for changes in ({}, dict(exact=far), dict(exact=[]), dict(exact=near, pixels_by_15_or_more=2)):
                with self.subTest(changes=changes), self.assertRaisesRegex(ValueError, "22"):
                    video.check_coverage(verified("core", difference=dict(over, **changes)))
        bad["difference"].update(largest=0, compared=99)
        for sample in (bad, verified("core")):
            with self.assertRaisesRegex(ValueError, "every frame"):
                video.check_coverage(sample)

    def test_loop_cpu_is_split_by_kind_and_by_quarter(self):
        # The scheduler spends 1 ms on a new frame, .1 on a held one and .5 on a repeat.
        cost = [1_000_000] * 10 + [100_000] * 60 + [500_000] * 30
        clock = [sum(cost[:i + 1]) for i in range(100)]
        row = dict(timed("draw"), arm="core", cpu_at_delivery_ns=dict(scheduler=clock, stream=[]))
        result = video.metrics(row, KINDS)
        self.assertEqual({k: round(v, 6) for k, v in result["loop_cpu_by_kind"]["scheduler"].items()},
                         dict(new=1, held=.1, repeat=.5))
        self.assertEqual(list(result["loop_cpu_by_kind"]), ["scheduler"])
        self.assertAlmostEqual(result["loop_cpu_by_quarter"]["scheduler"][1], .1)
        self.assertAlmostEqual(result["loop_cpu_by_quarter"]["scheduler"][3], .5)

    def test_gpu_time_by_node_and_kind(self):
        row = dict(node_ns={"published product": [300_000] * 10 + [0] * 90, "output": [1_600_000] * 100})
        result = video.nodes(row, KINDS)
        self.assertAlmostEqual(result["published product"]["every frame"], .03)
        self.assertEqual((result["published product"]["new"], result["published product"]["held"]), (.3, 0))
        self.assertEqual(result["output"]["repeat"], 1.6)
        self.assertNotIn("rules, new", result["output"])  # today's renderer has no estimates
        row["node_estimate_ns"] = {"published product": [700_000] * 10 + [0] * 90, "output": [2_000_000] * 100}
        result = video.nodes(row, KINDS)
        self.assertEqual((result["published product"]["rules, new"], result["output"]["rules, new"]), (.7, 2))

    def test_a_timed_run_matches_its_own_validated_row(self):
        ref = verified("reuse")
        video.match(ref, timed("reuse"))
        for key in ("arm", "row", "package", "adapter", "slots", "workers", "count", "width", "height",
                    "drawn", "reused", "kept", "tail", "sampled"):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                video.match(ref, dict(timed("reuse"), **{key: "changed"}))
        with self.assertRaises(ValueError):
            video.match(timed("reuse"), timed("reuse"))

    def test_report_keeps_drawn_and_delivered_apart(self):
        samples = [video.metrics(timed("reuse", ns, driver_allocations=5), KINDS) for ns in (1_000_000, 2_000_000, 4_000_000)]
        result = video.summary(samples)
        self.assertEqual((result["delivered"], result["drawn"]), (100, 40))
        self.assertAlmostEqual(result["fps"]["median"], 500)
        self.assertAlmostEqual(result["fps"]["low"], 250)
        self.assertAlmostEqual(result["fps"]["high"], 1000)
        self.assertAlmostEqual(result["ms_per_drawn_frame"]["median"], 5)
        self.assertAlmostEqual(result["driver_allocations_per_frame"], .05)

    def test_summary_gives_the_busiest_threads_range(self):
        def sample(ms, name="pool 2"):
            return video.metrics(timed("reuse", copy_cpu_ns=10_000_000,
                                       threads=[dict(id=1, name=name, ran_ns=ms * 1_000_000, queued_ns=0)]), KINDS)
        busiest = video.summary([sample(60), sample(110, "scheduler"), sample(210, "pool 11")])["cpu_by_thread"]["busiest"]
        self.assertEqual(busiest, dict(threads={"pool": 2, "scheduler": 1}, median=1.0, low=.5, high=2.0))
        self.assertNotIn("cpu_by_thread", video.summary([video.metrics(timed("reuse"), KINDS)]))

    def test_profile_sums_threads_by_name(self):
        threads = [dict(id=2, name="w", ran_ns=30_000_000, queued_ns=1_000_000), dict(id=3, name="w", ran_ns=10_000_000, queued_ns=0),
                   dict(id=4, name="main", ran_ns=5_000_000, queued_ns=0)]
        row = dict(timed("draw", threads=threads), mode="profile", gpu_ns=80_000_000, copy_gpu_ns=20_000_000, copies_timed=64)
        result = video.metrics(row, KINDS)
        self.assertEqual(result["threads"]["w"], dict(count=2, ran_ms_per_frame=.4, queued_ms_per_frame=.01))
        self.assertAlmostEqual(result["unlisted_cpu_ms_per_frame"], .05)
        self.assertAlmostEqual(result["draw_gpu_ms_per_drawn_frame"], .6)
        self.assertAlmostEqual(result["copy_gpu_ms_per_frame"], .2)
        self.assertEqual(result["copies_timed"], 64)
