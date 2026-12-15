#!/usr/bin/env python3
"""The expression rows' refit, off the GPU host, from an n4-expr-sweep log's raw record.

    python3 cpp/render/exprnodes/tools/expr_refit.py <n4-expr-metal-sweep.log>

Reads every `sweep_raw` line (check_gpu_test.cpp, SweepFitsAnUpperEnvelope): one per (sweep, point, pass, chunk) with its
grid, steps, seam words, operations, chunk units k and the 7 judged samples' median. Per evaluator and pass it finds the
tightest upper envelope on N3's charged columns by linear programming (minimise the summed estimate over every key of
every sweep, subject to the estimate at or above each key's median, every coefficient at or above 0), then adds 10% to
every term. Columns, as N3's lowering charges a chunk of k units (min(total, k x worst) for a count):
  every pass:   fixed x the declared dispatches (kDispatches: 3, 6, 6), unit x k;
  evaluate:     kEvaluations, min(samples x steps x ops, k x 64 x ops); kDepth, ops (total = worst: once a chunk);
  flags:        kSeamScan, min(seam words x steps x 64 x seam words, k x 64 x seam words).
A loop term (operations, depth, scan) that comes out at 0 leaves its pass Provisional. Refuses a log with an ineligible
line (a trace device's or a validated run's timings) or a key judged on other than 7 samples. Prints one JSON row per
evaluator, in cost.h's Coefficients fields, and per pass the keys that bind the envelope.

Not part of any gate job; its test is test_expr_refit.py beside it (python3 -m pytest cpp/render/exprnodes/tools).
"""
import json
import math
import sys

import numpy as np
from scipy.optimize import linprog

DISPATCHES = {0: 3, 1: 6, 2: 6}  # cost.h, kDispatches
GROUP = 64                       # abi.h, kGroupSize
HEADROOM = 1.10
PASSES = {0: "evaluate", 1: "fixup", 2: "flags"}
TERMS = {0: ["dispatch", "group", "operation", "latency"], 1: ["dispatch", "group"], 2: ["dispatch", "group", "scan"]}
LOOP_TERMS = {"operation", "latency", "scan"}


class Refused(Exception):
    pass


def read(lines):
    rows = []
    for line in lines:
        if not line.startswith('{"sweep_raw"'):
            continue
        r = json.loads(line)
        if not r.get("eligible"):
            raise Refused(f"an ineligible line (a trace or validated run's timings): {r['sweep_raw']}")
        if r["n"] != 7 or len(r["samples_ps"]) != 7:
            raise Refused(f"a key judged on {r['n']} samples, not 7: {r['sweep_raw']} pass {r['pass']} chunk {r['chunk']}")
        rows.append(r)
    if not rows:
        raise Refused("no sweep_raw lines")
    return rows


def columns(r):
    """N3's charged columns of one key, in TERMS[pass] order."""
    p, k, ops, s, st = r["pass"], r["k"], r["operations"], r["seam_words"], r["steps"]
    samples = r["u"] * r["v"]
    cols = [DISPATCHES[p], k]
    if p == 0:
        cols += [min(samples * st * ops, k * GROUP * ops), max(1, ops)]
    elif p == 2:
        cols += [min(s * st * GROUP * s, k * GROUP * s)]
    return cols


def envelope(X, y):
    scale = np.maximum(np.abs(X).max(0), 1e-30)
    Xs = X / scale
    res = linprog(Xs.sum(0), A_ub=-Xs, b_ub=-y, bounds=[(0, None)] * X.shape[1], method="highs")
    if res.status != 0:
        raise Refused(f"the envelope's linear program failed: {res.message}")
    return res.x / scale


def refit(rows):
    out = {}
    for ev in sorted({r["evaluator"] for r in rows}):
        row = {"evaluator": ev, "dispatch_ps": [0, 0, 0], "group_ps": [0, 0, 0], "operation_ps": 0, "latency_ps": 0,
               "scan_ps": 0, "provenance": ["", "", ""], "headroom": HEADROOM, "keys": [0, 0, 0], "binding": [[], [], []]}
        for p in (0, 1, 2):
            R = [r for r in rows if r["evaluator"] == ev and r["pass"] == p]
            if not R:
                raise Refused(f"{ev}: no keys of the {PASSES[p]} pass")
            X = np.array([columns(r) for r in R], float)
            y = np.array([float(r["median_ps"]) for r in R])
            env = envelope(X, y)
            pred = X @ env
            assert np.all(pred >= y * (1 - 1e-9) - 1e-6), "the envelope is under a median"
            # A coefficient under a thousandth of a picosecond is the solver's rounding of 0.
            terms = {t: int(math.ceil(v * HEADROOM)) if v > 1e-3 else 0 for t, v in zip(TERMS[p], env)}
            row["dispatch_ps"][p] = terms["dispatch"]
            row["group_ps"][p] = terms["group"]
            for t in ("operation", "latency", "scan"):
                if t in terms:
                    row[t + "_ps"] = terms[t]
            zero = [t for t in TERMS[p] if t in LOOP_TERMS and terms[t] == 0]
            row["provenance"][p] = "Provisional (zero-priced: " + ", ".join(zero) + ")" if zero else "eligible for Calibrated"
            row["keys"][p] = len(R)
            row["binding"][p] = [f"{r['sweep_raw']} s{r['sweep']} c{r['chunk']}" for r, e, m in zip(R, pred, y)
                                 if e <= m * 1.0005][:6]
        out[ev] = row
    return out


def main(argv):
    if len(argv) != 2:
        print(__doc__.strip().splitlines()[2].strip(), file=sys.stderr)
        return 2
    try:
        with open(argv[1]) as f:
            rows = read(f)
        for row in refit(rows).values():
            print(json.dumps(row))
    except Refused as e:
        print(f"expr_refit: refused: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
