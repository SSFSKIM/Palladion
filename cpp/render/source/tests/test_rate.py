"""CPU-only checks for pairing and the measurement gates. No renderer launch."""
import unittest

import rate


class RateTest(unittest.TestCase):
    def test_order_balances_every_arm_and_its_reverse(self):
        self.assertEqual(rate.orders(["legacy", "plain"], 4),
                         [["legacy", "plain"], ["plain", "legacy"]] * 2)
        rows = rate.orders(["legacy", "plain", "regions"], 6)
        self.assertEqual(len(set(map(tuple, rows))), 6)
        for i in range(0, 6, 2):
            self.assertEqual(rows[i], rows[i + 1][::-1])

    def test_own_validated_stream_only(self):
        reference = {"arm": "legacy", "mode": "verify", "adapter": "gpu", "package": "p",
                     "slots": 3, "workers": 0, "hash": "a", "count": 96, "width": 1920, "height": 1080}
        measured = dict(reference, mode="rate")
        rate.match(reference, measured)
        for key in ("arm", "hash", "package", "adapter", "workers", "slots", "count", "width", "height"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                rate.match(reference, dict(measured, **{key: "changed"}))

    def test_regions_must_preserve_plain_pixels_before_timing(self):
        plain = dict(package="p", adapter="gpu", hash="new")
        legacy = dict(plain, hash="old")
        refs = dict(legacy=legacy, plain=plain)
        rate.check_references(refs)
        rate.check_references(dict(refs, regions=plain.copy()))
        with self.assertRaisesRegex(ValueError, "regions"):
            rate.check_references(dict(refs, regions=dict(plain, hash="missing tile")))
        with self.assertRaisesRegex(ValueError, "device"):
            rate.check_references(dict(refs, legacy=dict(legacy, adapter="other")))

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
