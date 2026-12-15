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
    return {"sweep": "timed", "pass": pass_, "class": "apple_tile", "executor": "metal", "validation": "off",
            "diagnostic": False, "pattern": pattern, "n": n,
            "size": "640x360", "width": 64, "k": k, "chunk": chunk, "chunks": 1,
            "simple_groups": gs, "simple_commands": cmds if simple else 0, "simple_data_words": words if simple else 0,
            "complex_groups": gc, "complex_commands": 0 if simple else cmds, "complex_data_words": 0 if simple else words,
            "dispatches": 1, "estimate_ps": k * 1000, "warmup_ns": samples[0], "samples_ns": samples,
            "median_ps": samples[3] * 1000}


def summary(lines, **over):
    """The timed summary a whole sweep of `lines` ends with."""
    s = {"sweep": "timed-summary", "class": "apple_tile", "executor": "metal", "validation": "off",
         "diagnostic": False, "passes": len({l["pass"] for l in lines}),
         "points": len({(l["pass"], l["pattern"], l["n"], l["size"], l["width"], l["k"]) for l in lines}),
         "chunk_lines": len(lines), "unanswered": 0, "timestamps": True, "seconds": 1.0}
    s.update(over)
    return s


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


def run(lines, *args, tail=None):
    """sweep_fit.main over `lines` and, unless `tail` is given (a list of lines, or [] for none), their summary."""
    with tempfile.NamedTemporaryFile("w", suffix=".jsonl", delete=False) as f:
        f.write("not json\n")
        for l in lines:
            f.write(json.dumps(l) + "\n")
        for t in [summary(lines)] if tail is None else tail:
            f.write((t if isinstance(t, str) else json.dumps(t)) + "\n")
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


def production_scale():
    """Counts at the sweep's real scale (a whole 1080p frame of 32 striped layers reads 132,710,400 data words), with
    small true figures per count: a fit that judges singularity on unscaled normal equations drops a term here."""
    rng = random.Random(11)
    truth = {"fixed": 20_000_000, "group": 40_000, "cmd": 900, "dw": 9}
    out = []
    for pass_ in (0, 1):
        for groups in (69, 900, 8100):
            for n, cmds_per_group, words_per_cmd in ((1, 1, 0), (8, 8, 0), (1, 1, 512), (8, 8, 4096), (32, 32, 4096)):
                cmds = groups * cmds_per_group
                words = cmds * words_per_cmd
                t = truth["fixed"] + truth["group"] * groups + truth["cmd"] * cmds + truth["dw"] * words
                samples = sorted(int(t * rng.uniform(0.98, 1.04) / 1000) for _ in range(7))
                out.append({"sweep": "timed", "pass": pass_, "class": "apple_tile", "executor": "metal",
                            "validation": "off", "diagnostic": False, "pattern": f"p{words_per_cmd}", "n": n,
                            "size": f"{groups}", "width": 64, "k": groups, "chunk": 0, "chunks": 1,
                            "simple_groups": groups, "simple_commands": cmds, "simple_data_words": words,
                            "complex_groups": 0, "complex_commands": 0, "complex_data_words": 0, "dispatches": 1,
                            "estimate_ps": groups * 1000, "warmup_ns": samples[0], "samples_ns": samples,
                            "median_ps": samples[3] * 1000})
    return out, truth


class SweepFit(unittest.TestCase):
    def test_production_scale_counts_keep_every_term(self):
        lines, truth = production_scale()
        rc, _, objs = run(lines)
        self.assertEqual(rc, 0)
        fit = next(o for o in objs if o.get("fit") == "envelope")
        base = fit["least_squares_ps"]
        for term, true in (("fixed_per_dispatch", truth["fixed"]), ("per_group", truth["group"]),
                           ("per_command", truth["cmd"]), ("per_data_word", truth["dw"])):
            self.assertGreater(base[term], true * 0.8, term)
            self.assertLess(base[term], true * 1.25, term)
            self.assertGreater(fit["envelope_ps"][term], 0, term)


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

    def refused(self, lines, *args, tail=None, says):
        rc, text, objs = run(lines, *args, tail=tail)
        self.assertEqual(rc, 1, text)
        r = next(o for o in objs if o.get("fit") == "refused")
        self.assertTrue(any(says in e for e in r["errors"]), r["errors"])
        self.assertNotIn("static const graph::Cost", text)

    def test_only_unvalidated_metal_on_apple_tile_is_fitted(self):
        trace = [dict(l, executor="trace-apple", diagnostic=True) for l in corpus()]
        self.refused(trace, tail=[summary(trace, executor="trace-apple", diagnostic=True)], says="not metal")
        validated = [dict(l, validation="on") for l in corpus()]
        self.refused(validated, tail=[summary(validated, validation="on")], says="validation 'on'")
        vulkan = [dict(l, **{"class": "vulkan_core"}) for l in corpus()]
        self.refused(vulkan, tail=[summary(vulkan, **{"class": "vulkan_core"})], says="not apple_tile")
        # --diagnostic fits a trace log to check the harness, and prints no row.
        rc, text, objs = run(trace, "--diagnostic", tail=[summary(trace, executor="trace-apple", diagnostic=True)])
        self.assertEqual(rc, 0, text)
        self.assertNotIn("static const graph::Cost", text)
        self.assertEqual(objs[-1]["row"], "none")

    def test_an_incomplete_sweep_is_refused(self):
        lines = corpus()
        self.refused(lines, tail=[], says="0 timed summaries")
        self.refused(lines[:-3], tail=[summary(lines)], says="chunk lines, the summary says")
        one = [l for l in lines if l["pass"] == 0]
        self.refused(one, says="fewer than 2")
        no_median = [dict(l) for l in lines]
        no_median[5]["median_ps"] = None
        self.refused(no_median, says="not 7 samples and a median")
        short = [dict(l) for l in lines]
        short[2]["samples_ns"] = short[2]["samples_ns"][:6]
        self.refused(short, says="not 7 samples and a median")
        missing_point = [l for l in lines if not (l["pass"] == 1 and l["pattern"] == "solid" and l["n"] == 8)]
        self.refused(missing_point, says="the same points")
        chunky = [dict(l) for l in lines]
        chunky[0]["chunks"] = 2  # a point of two chunks that printed one
        self.refused(chunky, says="chunks [0] of [2]")
        self.refused(lines, tail=[summary(lines), '{"sweep": "timed", "pass": 0, "trunc'], says="malformed")


if __name__ == "__main__":
    unittest.main()
