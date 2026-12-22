"""CPU-only checks for finished-file rows. No daemon, encoder or decoder."""
import unittest

import movie


def video(**changes):
    timeline = [["a", "rendered"], ["a", "reused"], ["b", "rendered"], ["a", "rendered"]]
    return dict(dict(committed=4, cache=False, readbacks=0, sources=dict(rendered=3, reused=1), key_runs=3,
                     timeline=timeline, device="gpu", preset="master-1080p", preset_key="k", extent=[1920, 1080],
                     rate=[30, 1], package_hash="p", render_epoch="e", decoded_sha256="d", sink="hardware"), **changes)


class MovieTest(unittest.TestCase):
    def test_file_must_draw_each_run_once_without_the_cache(self):
        self.assertEqual(movie.identity(video(), 4)["drawn"], 3)
        for change in (dict(committed=3), dict(cache=True), dict(sources=dict(rendered=2, reused=1, cached=1)),
                       dict(sources=dict(rendered=4)), dict(readbacks=3)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                movie.identity(video(**change), 4)

    def test_changed_pictures_or_inputs_do_not_match(self):
        good = movie.identity(video(), 4)
        movie.match(good, movie.identity(video(), 4))
        for key in ("decoded_sha256", "package_hash", "device", "preset_key", "timeline"):
            with self.subTest(key=key), self.assertRaises(ValueError):
                movie.match(good, movie.identity(video(**{key: "x"}), 4))

    def test_engine_load_covers_only_the_encode(self):
        samples = [(t / 10, 0, 0, "0") for t in range(50)] + [(5 + t / 10, 80, 40, "0") for t in range(50)]
        load = movie.engine_load(samples, 5, 10)
        self.assertEqual((load["samples"], load["gpu_percent"], load["encoder_percent"]), (50, 80, 40))
        self.assertIsNone(movie.engine_load(samples, 9.9, 10))  # too short to read
        self.assertIsNone(movie.engine_load([*samples, (7, 0, 0, "1")], 5, 10))  # which GPU?

    def test_whole_job_and_encode_rates_stay_apart(self):
        takes = [dict(elapsed_ns=ns, encode_job_ns=ns // 2, stages={}, daemon_cpu_ns=ns, client_cpu_ns=ns // 4, threads={})
                 for ns in (2_000_000_000, 4_000_000_000, 5_000_000_000)]
        result = movie.summary(takes, dict(delivered=100, drawn=50))
        self.assertEqual(result["fps"], dict(median=25, low=20, high=50))
        self.assertEqual(result["encode_job_fps"]["median"], 50)
        self.assertEqual(result["daemon_cpu_ms_per_drawn_frame"]["median"], 80)
