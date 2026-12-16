"""expr_refit.py against a synthetic sweep log whose envelope is known.

    python3 -m pytest cpp/render/exprnodes/tools
"""
import importlib.util
import itertools
import json
import math
import pathlib

import numpy as np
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


def line(ev, p, pt, k, sweep, chunk, median, eligible=True, n=7, form="fused"):
    u, v, steps, ops, s, _ = pt
    samples = [median] * n
    return json.dumps({"sweep_raw": f"{ev} {u}x{v} steps {steps} ops {ops} k {k}", "eligible": eligible, "form": form,
                       "evaluator": ev, "u": u, "v": v, "steps": steps, "seam_words": s, "operations": ops,
                       "dispatch_ns": k * 1000, "sweep": sweep, "pass": p, "chunk": chunk, "d": 1, "k": k, "w": 0,
                       "estimate_ps": 0, "samples_ps": samples, "n": n, "median_ps": median})


def log(slack=lambda i: 0.0, true=None, points=None, **kw):
    true, points = true or TRUE, points or POINTS
    out, i, keys = [], 0, 0
    for ev, p, pt, sweep in itertools.product(true, (0, 1, 2), points, (0, 1)):
        for chunk, k in enumerate(pt[5]):
            r = {"pass": p, "k": k, "operations": pt[3], "seam_words": pt[4], "steps": pt[2], "u": pt[0], "v": pt[1],
                 "form": kw.get("form", "fused")}
            exact = sum(c * x for c, x in zip(true[ev][p], refit_mod.columns(r)))
            out.append(line(ev, p, pt, k, sweep, chunk, exact * (1 - slack(i)), **kw))
            keys += sweep == 0
            i += 1
    out.append(json.dumps({"sweep_manifest_keys": keys, "points": len(points)}))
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


def test_the_depth_is_charged_once_a_dispatch():
    r = {"pass": 0, "k": 35, "operations": 5010, "seam_words": 4, "steps": 1, "u": 128, "v": 128}
    assert refit_mod.columns(r)[3] == 5010  # per dispatch: kDispatches (1, fused) times in the totals
    assert refit_mod.columns(dict(r, k=1))[3] == 5010


def test_the_scripts_estimate_is_the_runtimes():
    cases = pathlib.Path(__file__).with_name("estimate_cases.txt").read_text().splitlines()
    n = 0
    for c in cases:
        if not c or c.startswith("#"):
            continue
        p, u, v, st, s, ops, d, g, op, lat, sc, k, expected, one = map(int, c.split())
        row = {"dispatch_ps": [d] * 3, "group_ps": [g] * 3, "operation_ps": op, "latency_ps": lat, "scan_ps": sc}
        r = {"pass": p, "u": u, "v": v, "steps": st, "seam_words": s, "operations": ops, "k": k}
        assert refit_mod.estimate(row, r) == expected, c
        assert refit_mod.single(row, r) == one, c
        n += 1
    assert n > 100


def without(lines, pred):
    return [x for x in lines if not (x.startswith('{"sweep_raw"') and pred(json.loads(x)))]


def test_an_incomplete_sweep_is_refused():
    lines = log()
    with pytest.raises(refit_mod.Refused, match="at least two"):
        refit_mod.read(without(lines, lambda r: r["sweep"] == 1))
    with pytest.raises(refit_mod.Refused, match="differ"):
        refit_mod.read(without(lines, lambda r: r["sweep"] == 1 and r["pass"] == 2 and r["chunk"] == 1))
    # a key missing from both sweeps: only the producer's count shows it
    with pytest.raises(refit_mod.Refused, match="manifest"):
        refit_mod.read(without(lines, lambda r: r["pass"] == 2 and r["chunk"] == 1 and r["evaluator"] == "tape"))
    with pytest.raises(refit_mod.Refused, match="twice"):
        refit_mod.read(lines + [next(x for x in lines if x.startswith('{"sweep_raw"'))])
    with pytest.raises(refit_mod.Refused, match="sweep_manifest_keys"):
        refit_mod.read([x for x in lines if not x.startswith('{"sweep_manifest_keys"')])


def test_a_median_that_is_not_its_samples_is_refused():
    lines = log()
    r = json.loads(lines[0])
    r["median_ps"] = 0
    with pytest.raises(refit_mod.Refused, match="logged median"):
        refit_mod.read([json.dumps(r)] + lines[1:])


def test_a_small_price_on_a_large_count_is_kept(monkeypatch):
    # The solver's 0.000743 ps a sample-operation, over billions of operations, is milliseconds: the rounding keeps it
    # (as 1 ps) because dropping it would leave medians uncovered; a tiny price that covers nothing is dropped.
    true = {"kernel": {0: [0, 0, 0.000743, 0], 1: [100_000, 16_000], 2: [10_000, 8_000, 2_000]}}
    points = [(128, 128, 1, 800_000, 4, [4, 9, 65, 100])]
    lines = log(true=true, points=points)
    real = refit_mod.envelope
    monkeypatch.setattr(refit_mod, "envelope",
                        lambda X, y: np.array([0.0, 0.0, 0.000743, 0.0004]) if X.shape[1] == 4 else real(X, y))
    row = refit_mod.refit(refit_mod.read(lines))["kernel"]
    assert row["operation_ps"] == 1
    assert row["latency_ps"] == 0


def test_a_row_that_misses_a_median_is_refused(monkeypatch):
    lines = log()
    real = refit_mod.envelope
    monkeypatch.setattr(refit_mod, "envelope", lambda X, y: real(X, y) * 0.5)
    with pytest.raises(refit_mod.Refused, match="under the median"):
        refit_mod.refit(refit_mod.read(lines))


def brute_minimum(X, y):
    """The least summed estimate over every vertex of {c >= 0, X c >= y}: an independent solve of the envelope's LP."""
    n = X.shape[1]
    A = np.vstack([X, np.eye(n)])
    b = np.concatenate([y, np.zeros(n)])
    best = None
    for rows in itertools.combinations(range(len(A)), n):
        M = A[list(rows)]
        if abs(np.linalg.det(M)) < 1e-12:
            continue
        c = np.linalg.solve(M, b[list(rows)])
        if np.all(c >= -1e-9) and np.all(X @ c >= y * (1 - 1e-9) - 1e-9):
            v = float((X @ c).sum())
            best = v if best is None else min(best, v)
    return best


def test_the_envelope_is_the_tightest():
    rng = np.random.default_rng(7)
    k = rng.integers(1, 200, 16).astype(float)
    w = rng.integers(1, 5000, 16).astype(float) * k
    X = np.stack([np.full(16, 3.0), k, w], 1)
    y = X @ np.array([20_000.0, 9_000.0, 40.0]) * (1 + rng.uniform(0, 0.4, 16))  # noisy medians
    env = refit_mod.envelope(X, y)
    best = brute_minimum(X, y)
    assert float((X @ env).sum()) == pytest.approx(best, rel=1e-6)
    # a merely feasible envelope (least squares raised to cover the largest residual) is not the tightest
    ls = np.linalg.lstsq(X, y, rcond=None)[0]
    ls = ls * max(y / (X @ ls))
    assert float((X @ ls).sum()) > best * 1.01


def test_a_line_of_no_form_is_refused():
    lines = [json.dumps({k: v for k, v in json.loads(x).items() if k != "form"}) if x.startswith('{"sweep_raw"') else x
             for x in log()]
    with pytest.raises(refit_mod.Refused, match="form"):
        refit_mod.read(lines)


def test_lines_of_two_forms_are_refused():
    lines = log()
    i = next(i for i, x in enumerate(lines) if x.startswith('{"sweep_raw"'))
    lines[i] = json.dumps(dict(json.loads(lines[i]), form="separate"))
    with pytest.raises(refit_mod.Refused, match="forms"):
        refit_mod.read(lines)


def test_a_separate_log_fits_the_separate_forms_rows():
    # Generated with the separate form's six fixed dispatches on fix-up and flags: its rows recover the same truth,
    # named separate; read as fused, the same medians would price the fixed term six times over.
    rows = refit_mod.refit(refit_mod.read(log(form="separate")))
    for ev, row in rows.items():
        assert row["form"] == "separate"
        for p in (1, 2):
            assert row["dispatch_ps"][p] == pytest.approx(math.ceil(TRUE[ev][p][0] * refit_mod.HEADROOM), rel=1e-3)
