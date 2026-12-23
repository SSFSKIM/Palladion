#!/usr/bin/env python3
"""The expression rows' refit, off the GPU host, from an n4-expr-sweep log's raw record.

    python3 cpp/render/exprnodes/tools/expr_refit.py <n4-expr-metal-sweep.log>

Reads every `sweep_raw` line (check_gpu_test.cpp, SweepFitsAnUpperEnvelope): one per (sweep, point, pass, chunk) with its
grid, steps, seam words, operations, chunk units k and the 7 judged samples' median. Per evaluator and pass it finds the
tightest upper envelope on N3's charged columns by linear programming (minimise the summed estimate over every key of
every sweep, subject to the estimate at or above each key's median, every coefficient at or above 0), then adds 10% to
every term. Columns, as N3's lowering charges a chunk of k units (min(total, k x worst) for a count):
  every pass:   fixed x the declared dispatches (kDispatches: 1, 1, 1, fused), unit x k;
  evaluate:     kEvaluations, min(samples x steps x ops, k x 64 x ops); kDepth, 1 x ops (total = worst, per dispatch);
  flags:        kSeamScan, min(seam words x steps x 64 x seam words, k x 64 x seam words).
A loop term (operations, depth, scan) that comes out at 0 leaves its pass Provisional. The row is in femtoseconds (N3's
Cost::Fs): every positive term is rounded up to a whole femtosecond after the headroom, and a term the solver left under
a thousandth of a picosecond is dropped only where the row still covers every median. The integer row is then checked,
through estimate() (cost.cpp's estimate_ps, the totals summed in femtoseconds and rounded up once to picoseconds, mirrored
with single_ps;
estimate_cases.txt pins both,
checked by cost_test.cpp and test_expr_refit.py), against every key's median; a row that misses one is refused.
Every line names its form (`form`), and only a fused log is fitted: the separate form's rows price nothing (the table
is the fused form's; the re-sit compares the forms by its interleaved pair), and its chunks record anything from one
rectangle to kSeparateDispatches, which no declared count matches.
Refuses: a line of no form, or of a form other than fused; an ineligible line (a trace device's or a validated run's timings); a key on other than 7 samples, or whose
logged median is not its samples' (the middle of the 7); fewer than two sweeps, sweeps whose (evaluator, point, pass,
chunk) keys differ or repeat, or a key count other than the producer's sweep_manifest_keys. Prints one JSON row per
evaluator, in cost.h's Coefficients fields (femtoseconds), and per pass the keys that bind the envelope.

Not part of any gate job; its test is test_expr_refit.py beside it (python3 -m pytest cpp/render/exprnodes/tools).
"""
import json
import math
import sys

import numpy as np
from scipy.optimize import linprog

DISPATCHES = {0: 1, 1: 1, 2: 1}  # cost.h, kDispatches (the fused form: one dispatch a chunk)
GROUP = 64                       # abi.h, kGroupSize
HEADROOM = 1.10
PASSES = {0: "evaluate", 1: "fixup", 2: "flags"}
TERMS = {0: ["dispatch", "group", "operation", "latency"], 1: ["dispatch", "group"], 2: ["dispatch", "group", "scan"]}
LOOP_TERMS = {"operation", "latency", "scan"}


class Refused(Exception):
    pass


def median7(samples):
    """N3's median of a key's 7 judged samples: the middle one."""
    return sorted(samples)[len(samples) // 2]


def read(lines):
    rows, manifest = [], None
    for line in lines:
        if line.startswith('{"sweep_manifest_keys"'):
            manifest = json.loads(line)["sweep_manifest_keys"]
        if not line.startswith('{"sweep_raw"'):
            continue
        r = json.loads(line)
        where = f"{r['sweep_raw']} sweep {r['sweep']} pass {r['pass']} chunk {r['chunk']}"
        if r.get("form") is None:
            raise Refused(f"a line of no form (its dispatches a chunk are unknown): {where}")
        if r["form"] != "fused":
            raise Refused(f"a line of the {r['form']} form: only a fused log is fitted (the separate form's rows price "
                          f"nothing; the re-sit compares the forms by its interleaved pair): {where}")
        if not r.get("eligible"):
            raise Refused(f"an ineligible line (a trace or validated run's timings): {where}")
        if r["n"] != 7 or len(r["samples_ps"]) != 7:
            raise Refused(f"a key judged on {len(r['samples_ps'])} samples, not 7: {where}")
        m = median7(r["samples_ps"])
        if r["median_ps"] != m:
            raise Refused(f"a logged median of {r['median_ps']} ps, its samples' is {m}: {where}")
        r["median_ps"] = m
        rows.append(r)
    if not rows:
        raise Refused("no sweep_raw lines")
    sweeps = {}
    for r in rows:
        key = (r["evaluator"], r["sweep_raw"], r["pass"], r["chunk"])
        keys = sweeps.setdefault(r["sweep"], set())
        if key in keys:
            raise Refused(f"a key twice in sweep {r['sweep']}: {key}")
        keys.add(key)
    if len(sweeps) < 2:
        raise Refused(f"{len(sweeps)} sweep(s); at least two are required")
    first = sweeps[min(sweeps)]
    for s_, keys in sweeps.items():
        if keys != first:
            raise Refused(f"sweep {s_} has {len(keys)} keys, sweep {min(sweeps)} {len(first)}; they differ by "
                          f"{len(keys ^ first)}")
    if manifest is None:
        raise Refused("no sweep_manifest_keys line: the producer's key count is unknown")
    if len(first) != manifest:
        raise Refused(f"{len(first)} keys a sweep, the producer's manifest {manifest}")
    return rows


def columns(r):
    """N3's charged columns of one key, in TERMS[pass] order."""
    p, k, ops, s, st = r["pass"], r["k"], r["operations"], r["seam_words"], r["steps"]
    samples = r["u"] * r["v"]
    d = DISPATCHES[p]
    cols = [d, k]
    if p == 0:
        cols += [min(samples * st * ops, k * GROUP * ops), d * max(1, ops)]  # depth: per dispatch
    elif p == 2:
        cols += [min(s * st * GROUP * s, k * GROUP * s)]
    return cols


def charged(row, r, times):
    """cost.cpp's charged(), in femtoseconds: the fixed term and the per-dispatch depth `times` times, the rest once."""
    p, k, ops, s, st = r["pass"], r["k"], r["operations"], r["seam_words"], r["steps"]
    count = r["u"] * r["v"]
    t = times * row["dispatch_fs"][p] + row["group_fs"][p] * k
    if p == 0:
        t += row["operation_fs"] * min(count * st * ops, k * GROUP * ops)
        t += times * row["latency_fs"] * min(max(1, ops), k * max(1, ops))
    if p == 2:
        t += row["scan_fs"] * min(s * st * GROUP * s, k * GROUP * s)
    return t


def ps(fs):
    """Femtoseconds rounded up once to whole picoseconds, as the lowering rounds a summed estimate."""
    return -(-fs // 1000)


def estimate(row, r):
    """cost.cpp's estimate_ps (PassCut::at, PassSite::estimate_ps): every dispatch of the chunk's record call."""
    return ps(charged(row, r, DISPATCHES[r["pass"]]))


def single(row, r):
    """cost.cpp's single_ps (PassCut::single): one dispatch, what the bound holds to dispatch_ns."""
    return ps(charged(row, r, 1))


def envelope(X, y):
    scale = np.maximum(np.abs(X).max(0), 1e-30)
    Xs = X / scale
    res = linprog(Xs.sum(0), A_ub=-Xs, b_ub=-y, bounds=[(0, None)] * X.shape[1], method="highs")
    if res.status != 0:
        raise Refused(f"the envelope's linear program failed: {res.message}")
    return res.x / scale


FIELDS = {"dispatch": "dispatch_fs", "group": "group_fs", "operation": "operation_fs", "latency": "latency_fs",
          "scan": "scan_fs"}
PER_PASS = ("dispatch_fs", "group_fs")


def put(row, p, t, v):
    if FIELDS[t] in PER_PASS:
        row[FIELDS[t]][p] = v
    else:
        row[FIELDS[t]] = v


def covers(row, R):
    return all(estimate(row, r) >= r["median_ps"] for r in R)


def refit(rows):
    out = {}
    for ev in sorted({r["evaluator"] for r in rows}):
        row = {"evaluator": ev, "dispatch_fs": [0, 0, 0], "group_fs": [0, 0, 0], "operation_fs": 0, "latency_fs": 0,
               "scan_fs": 0, "provenance": ["", "", ""], "headroom": HEADROOM, "keys": [0, 0, 0], "binding": [[], [], []]}
        for p in (0, 1, 2):
            R = [r for r in rows if r["evaluator"] == ev and r["pass"] == p]
            if not R:
                raise Refused(f"{ev}: no keys of the {PASSES[p]} pass")
            X = np.array([columns(r) for r in R], float)
            y = np.array([float(r["median_ps"]) for r in R])
            env = envelope(X, y)
            # Every positive term (the envelope is in picoseconds) rounded up to a whole femtosecond after the headroom.
            for t, v in zip(TERMS[p], env):
                put(row, p, t, int(math.ceil(v * HEADROOM * 1000)) if v > 0 else 0)
            # A term the solver left under a thousandth of a picosecond is dropped only where coverage survives.
            for t, v in zip(TERMS[p], env):
                if 0 < v < 1e-3:
                    kept = row[FIELDS[t]][p] if FIELDS[t] in PER_PASS else row[FIELDS[t]]
                    put(row, p, t, 0)
                    if not covers(row, R):
                        put(row, p, t, kept)
            # The integer row, through the runtime's formula, against every median.
            short = [r for r in R if estimate(row, r) < r["median_ps"]]
            if short:
                r = short[0]
                raise Refused(f"{ev} {PASSES[p]}: the row estimates {estimate(row, r)} ps under the median "
                              f"{r['median_ps']} ps of {r['sweep_raw']} chunk {r['chunk']} ({len(short)} keys)")
            zero = [t for t in TERMS[p] if t in LOOP_TERMS
                    and (row[FIELDS[t]] if FIELDS[t] not in PER_PASS else row[FIELDS[t]][p]) == 0]
            row["provenance"][p] = "Provisional (zero-priced: " + ", ".join(zero) + ")" if zero else "eligible for Calibrated"
            row["keys"][p] = len(R)
            pred = X @ env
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
