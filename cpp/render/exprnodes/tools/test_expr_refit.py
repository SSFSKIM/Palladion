"""expr_refit.py against a synthetic sweep log whose envelope is known.

    python3 -m pytest cpp/render/exprnodes/tools
"""
import importlib.util
import itertools
import json
import math
import pathlib

import pytest

spec = importlib.util.spec_from_file_location("expr_refit", pathlib.Path(__file__).with_name("expr_refit.py"))
refit_mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(refit_mod)

TRUE = {  # per evaluator: the coefficients that generate the medians
    "tape": {0: [130_000, 24_000, 300, 850_000], 1: [100_000, 16_000], 2: [10_000, 8_000, 2_000]},
    "kernel": {0: [25_000, 24_000, 10, 8_000], 1: [100_000, 16_000], 2: [10_000, 8_000, 2_000]},
}
POINTS = [  # (u, v, steps, operations, seam words, k values)
    (128, 128, 1, 120, 4, [4, 9, 65]),
    (128, 128, 1, 5010, 4, [4, 9, 35]),
    (16, 16, 8, 10, 1, [1, 2, 11]),
    (512, 512, 1, 10, 16, [129, 1028]),
    (2, 8192, 1, 10, 129, [13, 97]),
    (5, 8192, 1, 10, 129, [64, 128]),
]


def line(ev, p, pt, k, sweep, chunk, median, eligible=True, n=7):
    u, v, steps, ops, s, _ = pt
    samples = [median] * n
    return json.dumps({"sweep_raw": f"{ev} {u}x{v} steps {steps} ops {ops} k {k}", "eligible": eligible,
                       "evaluator": ev, "u": u, "v": v, "steps": steps, "seam_words": s, "operations": ops,
                       "dispatch_ns": k * 1000, "sweep": sweep, "pass": p, "chunk": chunk, "d": 1, "k": k, "w": 0,
                       "estimate_ps": 0, "samples_ps": samples, "n": n, "median_ps": median})


def log(slack=lambda i: 0.0, **kw):
    out, i = [], 0
    for ev, p, pt, sweep in itertools.product(TRUE, (0, 1, 2), POINTS, (0, 1)):
        for chunk, k in enumerate(pt[5]):
            r = {"pass": p, "k": k, "operations": pt[3], "seam_words": pt[4], "steps": pt[2], "u": pt[0], "v": pt[1]}
            exact = sum(c * x for c, x in zip(TRUE[ev][p], refit_mod.columns(r)))
            out.append(line(ev, p, pt, k, sweep, chunk, exact * (1 - slack(i)), **kw))
            i += 1
    return out


def test_an_exact_log_gives_its_coefficients_plus_headroom():
    rows = refit_mod.refit(refit_mod.read(log()))
    for ev, t in TRUE.items():
        r = rows[ev]
        for p in (0, 1, 2):
            assert r["dispatch_ps"][p] == pytest.approx(math.ceil(t[p][0] * 1.1), rel=1e-3)
            assert r["group_ps"][p] == pytest.approx(math.ceil(t[p][1] * 1.1), rel=1e-3)
        assert r["operation_ps"] == pytest.approx(math.ceil(t[0][2] * 1.1), rel=1e-3)
        assert r["latency_ps"] == pytest.approx(math.ceil(t[0][3] * 1.1), rel=1e-3)
        assert r["scan_ps"] == pytest.approx(math.ceil(t[2][2] * 1.1), rel=1e-3)
        assert all(x == "eligible for Calibrated" for x in r["provenance"])


def test_the_envelope_is_at_or_above_every_median():
    # medians scattered below the generating form: the envelope still covers every one, and never exceeds the form
    lines = log(slack=lambda i: (i * 37 % 11) / 40)
    rows = refit_mod.read(lines)
    out = refit_mod.refit(rows)
    for r in rows:
        row = out[r["evaluator"]]
        p = r["pass"]
        c = [row["dispatch_ps"][p], row["group_ps"][p]] + (
            [row["operation_ps"], row["latency_ps"]] if p == 0 else [row["scan_ps"]] if p == 2 else [])
        assert sum(a * b for a, b in zip(c, refit_mod.columns(r))) >= r["median_ps"]


def test_a_loop_term_at_zero_leaves_its_pass_provisional():
    saved = TRUE["kernel"][0][3]
    TRUE["kernel"][0][3] = 0
    try:
        row = refit_mod.refit(refit_mod.read(log()))["kernel"]
    finally:
        TRUE["kernel"][0][3] = saved
    assert row["latency_ps"] == 0
    assert row["provenance"][0].startswith("Provisional")
    assert row["provenance"][1] == "eligible for Calibrated"


def test_ineligible_timings_are_refused():
    with pytest.raises(refit_mod.Refused, match="ineligible"):
        refit_mod.read(log(eligible=False))


def test_a_key_on_fewer_than_seven_samples_is_refused():
    with pytest.raises(refit_mod.Refused, match="6 samples"):
        refit_mod.read(log(n=6))


def test_the_depth_is_charged_once_a_chunk():
    r = {"pass": 0, "k": 35, "operations": 5010, "seam_words": 4, "steps": 1, "u": 128, "v": 128}
    assert refit_mod.columns(r)[3] == 5010
    assert refit_mod.columns(dict(r, k=1))[3] == 5010
