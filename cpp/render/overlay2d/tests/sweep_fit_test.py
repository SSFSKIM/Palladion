#!/usr/bin/env python3
"""sweep_fit.py on synthetic sweep lines (no device): the envelope holds every median of every pass with its headroom,
recovers known terms near their values, names the largest sample over it, and keeps the row Provisional when a term was
not varied on its own."""
import io
import json
import os
import random
import sys
import tempfile
import unittest
from contextlib import redirect_stdout

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sweep_fit  # noqa: E402

TRUE = {"fixed": 30_000_000, "gs": 400_000, "gc": 900_000, "cmd": 60_000, "dw": 2_000}  # picoseconds


def line(pattern, n, groups, simple, cmds, words, k, chunk, pass_, rng, outlier=1.0):
    gs, gc = (groups, 0) if simple else (0, groups)
    t = TRUE["fixed"] + TRUE["gs"] * gs + TRUE["gc"] * gc + TRUE["cmd"] * cmds + TRUE["dw"] * words
    samples = sorted(int(t * rng.uniform(0.97, 1.08) / 1000) for _ in range(7))
    samples[-1] = int(samples[-1] * outlier)
    return {"sweep": "timed", "pass": pass_, "class": "apple_tile", "executor": "metal", "pattern": pattern, "n": n,
            "size": "640x360", "width": 64, "k": k, "chunk": chunk, "chunks": 4,
            "simple_groups": gs, "simple_commands": cmds if simple else 0, "simple_data_words": words if simple else 0,
            "complex_groups": gc, "complex_commands": 0 if simple else cmds, "complex_data_words": 0 if simple else words,
            "dispatches": 1, "estimate_ps": k * 1000, "warmup_ns": samples[0], "samples_ns": samples,
            "median_ps": samples[3] * 1000}


def corpus(vary_words=True, outlier=1.0):
    rng = random.Random(7)
    out = []
    for pass_ in (0, 1):
        for k in (8, 32, 128):
            out.append(line("empty", 0, k, True, 0, 0, k, 0, pass_, rng))
            for n in (1, 8, 32):
                out.append(line("solid", n, k, True, n * k, 0, k, 0, pass_, rng))
                words = n * k * 128 if vary_words else 0
                out.append(line("stripes", n, k, False, n * k, words, k, 0, pass_, rng, outlier))
    return out


def run(lines, *args):
    with tempfile.NamedTemporaryFile("w", suffix=".jsonl", delete=False) as f:
        f.write("not json\n")
        for l in lines:
            f.write(json.dumps(l) + "\n")
        path = f.name
    buf = io.StringIO()
    try:
        with redirect_stdout(buf):
            rc = sweep_fit.main(["sweep_fit.py", "--head", "abc123", "--date", "2026-12-15", *args, path])
    finally:
        os.unlink(path)
    text = buf.getvalue()
    objs = [json.loads(l) for l in text.splitlines() if l.startswith("{")]
    return rc, text, objs


class SweepFit(unittest.TestCase):
    def test_the_envelope_holds_every_median_of_every_pass_with_headroom(self):
        rc, text, objs = run(corpus())
        self.assertEqual(rc, 0)
        per_point = [o for o in objs if "point" in o]
        self.assertEqual(len(per_point), len(corpus()))
        for o in per_point:
            self.assertGreaterEqual(o["envelope_ps"], o["median_ps"] * 1.10 * (1 - 1e-12))
        fit = next(o for o in objs if o.get("fit") == "envelope")
        self.assertEqual(fit["provenance"], "Calibrated")
        env = fit["envelope_ps"]
        # Near the truth, and above it: the envelope holds the spread (up to 8% here) and the headroom.
        self.assertGreaterEqual(env["per_command"], TRUE["cmd"])
        self.assertLess(env["per_command"], TRUE["cmd"] * 1.6)
        self.assertGreaterEqual(env["per_data_word"], TRUE["dw"] * 0.9)
        self.assertLess(env["per_data_word"], TRUE["dw"] * 1.6)
        self.assertIn("graph::Cost::Provenance::Calibrated", text)
        self.assertIn("static const graph::Cost apple{", text)
        self.assertIn("n4-2d-sweep job's timed", text)
        self.assertIn("2026-12-15 on metal at abc123", text)
        self.assertIn("10% headroom", text)

    def test_the_largest_single_sample_over_the_envelope_is_named(self):
        rc, _, objs = run(corpus(outlier=1.6))
        self.assertEqual(rc, 0)
        worst = next(o for o in objs if "largest_sample_over_envelope" in o)
        self.assertGreater(worst["largest_sample_over_envelope"], 1.0)
        self.assertEqual(worst["at"]["pattern"], "stripes")

    def test_a_term_not_varied_on_its_own_keeps_the_row_provisional(self):
        rc, text, objs = run(corpus(vary_words=False))
        self.assertEqual(rc, 0)
        fit = next(o for o in objs if o.get("fit") == "envelope")
        self.assertEqual(fit["provenance"], "Provisional")
        self.assertFalse(fit["varied_on_its_own"]["per_data_word"])
        self.assertIn("did not vary per_data_word on its own", text)
        self.assertIn("graph::Cost::Provenance::Provisional", text)

    def test_no_timed_median_is_an_error(self):
        rc, _, objs = run([{"sweep": "timed", "median_ps": None}])
        self.assertEqual(rc, 1)
        self.assertEqual(objs[0]["fit"], "none")


if __name__ == "__main__":
    unittest.main()
