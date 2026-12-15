#!/usr/bin/env python3
"""The timed sweep's fit (C12 N4's 2D nodes, D21): apple_tile's resolve row as an upper bound, never the fit's centre.

    sweep_fit.py [--job NAME] [--head SHA] [--date YYYY-MM-DD] [--headroom 0.10] <sweep log>...

Reads pld-overlay2d-sweep's timed lines (Overlay2dSweep.Timed: one JSON line per chunk of every point and pass, with
"sweep": "timed", the chunk's own counts per list, the dispatches it records, its seven samples after a discarded
warm-up and their median), and fits, over every median of every pass,

    median <= dispatches * fixed + groups * per_group + commands * per_command + data_words * per_data_word

(groups, commands and data words of both lists): non-negative least squares, then raised until no median of any pass is above
it (the smaller of two raises: the fixed term by the largest shortfall per dispatch, or every term by the largest
median / fit ratio), then the headroom on every term (10%), every figure rounded up to a picosecond. A Calibrated row
fails the judge when a median exceeds its estimate with no margin, so the row must already hold the spread.

It prints, as JSON lines: per point and pass, its median, the least-squares fit and the envelope; the largest single
sample over the envelope; whether each count term was varied on its own (two points equal in every other count and
different in it); then the row in cost.cpp's form and the comment that goes above it (the job, the sitting: date,
executor and head, and the headroom). The row's per-group term is unit_ps, a group of either list (the envelope holds
both lists' groups); its command and data-word terms are on both lists' counts (kCommands, kDataWords), which the lowering charges at min(total, e x the heaviest group's), at least a chunk's own counts. A term
the sweep did not vary on its own leaves the row Provisional, and the line says which.

It refuses (exit 1, a "refused" line naming why) anything but one whole timed sweep of unvalidated Metal on apple_tile:
a malformed line, no summary or more than one, fewer than two passes, a pass missing a point or a point missing a chunk,
a line without seven samples and their median, a trace or validated run (--diagnostic fits those to check the harness,
and prints no row).
"""
import argparse
import datetime
import json
import math
import sys

TERMS = ("fixed_per_dispatch", "per_group", "per_command", "per_data_word")
VARIED = (("per_group", 1), ("per_command", 2), ("per_data_word", 3))
KEY = ("pattern", "n", "size", "width", "k", "chunk")


def features(p):
    return [
        float(p["dispatches"]),
        float(p["simple_groups"] + p["complex_groups"]),
        float(p["simple_commands"] + p["complex_commands"]),
        float(p["simple_data_words"] + p["complex_data_words"]),
    ]


def solve(a, b):
    """a x = b by Gaussian elimination with partial pivoting; None when singular."""
    n = len(b)
    m = [row[:] + [b[i]] for i, row in enumerate(a)]
    scale = max([abs(v) for row in a for v in row] + [1.0])
    for c in range(n):
        piv = max(range(c, n), key=lambda r: abs(m[r][c]))
        if abs(m[piv][c]) <= 1e-12 * scale:
            return None
        m[c], m[piv] = m[piv], m[c]
        for r in range(n):
            if r != c and m[r][c] != 0.0:
                f = m[r][c] / m[c][c]
                for k in range(c, n + 1):
                    m[r][k] -= f * m[c][k]
    return [m[i][n] / m[i][i] for i in range(n)]


def least_squares(xs, ys, active):
    """Least squares over the `active` columns, each column scaled to unit norm first (a 1080p frame's data words are
    10^8 where its dispatches are 1, so the unscaled normal equations' tolerance would drop a full-rank column), the
    coefficients scaled back."""
    cols = [c for c in sorted(active) if any(x[c] != 0.0 for x in xs)]
    out = [0.0] * len(xs[0])
    norm = {c: math.sqrt(sum(x[c] * x[c] for x in xs)) for c in cols}
    while cols:
        ata = [[sum(x[i] * x[j] for x in xs) / (norm[i] * norm[j]) for j in cols] for i in cols]
        aty = [sum(x[i] * y for x, y in zip(xs, ys)) / norm[i] for i in cols]
        z = solve(ata, aty)
        if z is not None:
            for c, v in zip(cols, z):
                out[c] = v / norm[c]
            return out
        cols.pop()  # a column no point varies, or collinear with others: dropped (its term stays zero)
    return out


def nnls(xs, ys):
    """Non-negative least squares on four terms: the most negative term dropped until none is."""
    active = set(range(len(xs[0])))
    while True:
        c = least_squares(xs, ys, active)
        neg = [i for i in active if c[i] < 0]
        if not neg:
            return [max(0.0, v) for v in c]
        active.discard(min(neg, key=lambda i: c[i]))


def predict(c, x):
    return sum(a * b for a, b in zip(c, x))


def envelope(xs, ys, headroom):
    """(least squares, envelope with headroom, how it was raised)."""
    base = nnls(xs, ys)
    if base[0] <= 0.0:
        base[0] = 1.0  # a dispatch costs something: the fixed term is never zero
    delta = max(max((y - predict(base, x)) / x[0] for x, y in zip(xs, ys)), 0.0)
    add = [base[0] + delta] + base[1:]
    scale = max(max(y / predict(base, x) for x, y in zip(xs, ys)), 1.0)
    mul = [v * scale for v in base]
    if sum(predict(add, x) for x in xs) <= sum(predict(mul, x) for x in xs):
        raised, how = add, {"raise": "fixed", "fixed_added_ps": math.ceil(delta)}
    else:
        raised, how = mul, {"raise": "scale", "scale": scale}
    how["headroom"] = headroom
    env = [float(math.ceil(v * (1.0 + headroom))) for v in raised]
    for x, y in zip(xs, ys):
        assert y * (1.0 + headroom) <= predict(env, x) * (1 + 1e-12), (x, y)
    return base, env, how


def varied(points):
    """Per count term, whether two points are equal in every other count and differ in it."""
    out = {}
    for name, i in VARIED:
        seen = {}
        ok = False
        for p in points:
            x = features(p)[1:]
            rest = tuple(v for j, v in enumerate(x) if j != i - 1)
            seen.setdefault(rest, set()).add(x[i - 1])
            if len(seen[rest]) > 1:
                ok = True
                break
        out[name] = ok
    return out


def row(c, calibrated):
    fixed, group, cmd, dw = (int(v) for v in c)
    prov = "Calibrated" if calibrated else "Provisional"
    return (f"static const graph::Cost apple{{{fixed:_}, {group:_}, {{{{kCommands, {cmd:_}}}, "
            f"{{kDataWords, {dw:_}}}}}, 2,\n                                 graph::Cost::Provenance::{prov}}};"
            ).replace("_", "'")


def comment(args, executor, how, calibrated, missing, worst_sample):
    lines = [
        f"apple_tile, {'CALIBRATED' if calibrated else 'PROVISIONAL'}: the upper envelope of the {args.job} job's timed",
        f"sweep (pld-overlay2d-sweep, Overlay2dSweep.Timed) sat {args.date} on {executor} at {args.head}: every chunk's",
        "median over 7 repeats after a discarded warm-up, over two passes, fitted by non-negative least squares, raised",
        f"({how['raise']}) to at or above every median and then {round(how['headroom'] * 100)}% headroom on every term",
        "(tests/sweep_fit.py). Groups, commands and data words are counted over both lists.",
        f"The largest single sample is {worst_sample:.3f} of its envelope.",
    ]
    if not calibrated:
        lines.append("Provisional: the sweep did not vary " + ", ".join(missing) + " on its own.")
    return "\n".join("  // " + l for l in lines)


def median_ps(ns):
    """N3's median_ps: picoseconds, the middle sample or the mean of the two middle ones (integer, as the C++)."""
    v = sorted(ns)
    m = len(v) // 2
    return v[m] * 1000 if len(v) % 2 else (v[m - 1] + v[m]) * 1000 // 2


def read(paths):
    """(timed lines, summaries, errors): every line that opens a JSON object must parse."""
    points, summaries, errors = [], [], []
    for path in paths:
        with open(path) as f:
            for no, line in enumerate(f, 1):
                line = line.strip()
                if not line.startswith("{"):
                    continue
                try:
                    p = json.loads(line)
                except json.JSONDecodeError:
                    errors.append(f"{path}:{no}: a malformed line")
                    continue
                if p.get("sweep") == "timed":
                    points.append(p)
                elif p.get("sweep") == "timed-summary":
                    summaries.append(p)
    return points, summaries, errors


def source_errors(p, what):
    """Only an unvalidated Metal run on apple_tile is a measurement (trace answers 2 ns a bracket; validation slows)."""
    out = []
    if p.get("class") != "apple_tile":
        out.append(f"{what}: class {p.get('class')!r}, not apple_tile")
    if p.get("executor") != "metal":
        out.append(f"{what}: executor {p.get('executor')!r}, not metal")
    if p.get("validation") != "off":
        out.append(f"{what}: validation {p.get('validation')!r}, not off")
    if p.get("diagnostic") is not False:
        out.append(f"{what}: marked diagnostic")
    return out


def completeness(points, summaries, repeats=7, min_passes=2):
    """Errors unless the log is one whole timed sweep: its summary, every pass, every point in every pass, every chunk
    of every point, seven samples and their median on every line."""
    errors = []
    if len(summaries) != 1:
        return [f"{len(summaries)} timed summaries (a whole sweep prints one, at its end)"]
    sm = summaries[0]
    passes = sm.get("passes")
    if not isinstance(passes, int) or passes < min_passes:
        errors.append(f"{passes} passes, fewer than {min_passes}")
    if sm.get("chunk_lines") != len(points):
        errors.append(f"{len(points)} chunk lines, the summary says {sm.get('chunk_lines')}")
    runs = {}
    for i, p in enumerate(points):
        s = p.get("samples_ns")
        if not isinstance(s, list) or len(s) != repeats or p.get("median_ps") is None:
            errors.append(f"line {i}: not {repeats} samples and a median")
        elif median_ps(s) != p["median_ps"]:
            errors.append(f"line {i}: median {p['median_ps']} is not its samples' {median_ps(s)}")
        key = tuple(p.get(k) for k in KEY[:-1])
        runs.setdefault(p.get("pass"), {}).setdefault(key, []).append(p)
    if sm.get("points") != sum(len(v) for v in runs.values()):
        errors.append(f"{sum(len(v) for v in runs.values())} point-runs, the summary says {sm.get('points')}")
    if isinstance(passes, int) and sorted(runs) != list(range(passes)):
        errors.append(f"passes {sorted(runs)}, not 0..{passes - 1}")
    keys = [set(v) for v in runs.values()]
    if keys and any(k != keys[0] for k in keys):
        errors.append("the passes did not run the same points")
    for pass_, by in runs.items():
        for key, lines in by.items():
            want = {l.get("chunks") for l in lines}
            got = sorted(l.get("chunk") for l in lines)
            if len(want) != 1 or got != list(range(next(iter(want)) or 0)):
                errors.append(f"pass {pass_} {key}: chunks {got} of {sorted(want, key=str)}")
    return errors


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    ap.add_argument("--job", default="n4-2d-sweep")
    ap.add_argument("--head", default="<head>")
    ap.add_argument("--date", default=datetime.date.today().isoformat())
    ap.add_argument("--headroom", type=float, default=0.10)
    ap.add_argument("--diagnostic", action="store_true",
                    help="fit a trace or validated log to check the harness: no row is printed")
    ap.add_argument("logs", nargs="+")
    args = ap.parse_args(argv[1:])
    points, summaries, errors = read(args.logs)
    errors += completeness(points, summaries)
    if not args.diagnostic:
        for sm in summaries:
            errors += source_errors(sm, "the summary")
        bad = sorted({e.split(": ", 1)[1] for i, p in enumerate(points) for e in source_errors(p, f"line {i}")})
        errors += [f"timed lines: {b}" for b in bad]
    if not points:
        errors.append("no timed line")
    if errors:
        print(json.dumps({"fit": "refused", "errors": errors[:20], "error_count": len(errors)}))
        return 1
    xs = [features(p) for p in points]
    ys = [float(p["median_ps"]) for p in points]
    base, env, how = envelope(xs, ys, args.headroom)
    for p, x, y in zip(points, xs, ys):
        print(json.dumps({"point": {k: p.get(k) for k in KEY}, "pass": p.get("pass"), "median_ps": y,
                          "fitted_ps": round(predict(base, x)), "envelope_ps": predict(env, x)}))
    worst, worst_at = 0.0, None
    for p, x in zip(points, xs):
        for s in p.get("samples_ns", []):
            r = s * 1000.0 / predict(env, x)
            if r > worst:
                worst, worst_at = r, ({k: p.get(k) for k in KEY} | {"pass": p.get("pass"), "sample_ns": s})
    terms = varied(points)
    missing = [k for k, ok in terms.items() if not ok]
    calibrated = not missing
    executor = sorted({p.get("executor", "?") for p in points})
    print(json.dumps({"largest_sample_over_envelope": worst, "at": worst_at}))
    print(json.dumps({"fit": "envelope", "points": len(points), "least_squares_ps": dict(zip(TERMS, base)),
                      "envelope_ps": dict(zip(TERMS, env)), "margin": how, "varied_on_its_own": terms,
                      "provenance": "Calibrated" if calibrated else "Provisional"}))
    if args.diagnostic:
        print(json.dumps({"row": "none", "why": "--diagnostic: a check of the harness, not a measurement"}))
        return 0
    print(comment(args, "/".join(executor), how, calibrated, missing, worst))
    print(row(env, calibrated))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
