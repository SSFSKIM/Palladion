"""N4 forecast/capacity gate adapter. These validated logs can only establish work counts."""
import hashlib
import json
from pathlib import Path
import re
import statistics
from collections import defaultdict
from itertools import product

POOLS = ("nodes", "edges", "tail32", "tail128", "tail512", "tail4096", "lists")
ARMS = set(product(range(2), repeat=2))


def _names(n):
    """The pools of a row of n: the logs from before the short lists had a queue of their own have six."""
    if n not in (len(POOLS) - 1, len(POOLS)):
        raise ValueError("invalid per-step demand")
    return POOLS[:n]


def compare(first, before, after):
    delta = [a-b for a, b in zip(before, after, strict=True)]
    windows = [sum(delta[i:i+10]) for i in range(len(delta)-9)]
    best = max(windows)
    return dict(saved=sum(delta), largest_ten_frame_saving=best, first_of_window=first+windows.index(best),
                remaining_saving=sum(delta)-best, worst_ten_frame_loss=max(0, -min(windows)))


def _fields(line):
    return {k: int(v) for k, v in re.findall(r"\b(\w+)=(\d+)", line)}


def _phase(first, n, frames, totals):
    indices = range(first, first+n)
    rows = [frames[i] for i in indices]
    if any(set(f) != ARMS or len({v["pools"] for v in f.values()}) != 1 for f in rows):
        raise ValueError("missing arm or inconsistent final demands")
    pools = {}
    names = _names(len(rows[0][0, 0]["pools"]))
    for name, series in zip(names, zip(*(r[0, 0]["pools"] for r in rows), strict=True), strict=True):
        varying = len(set(series[1:])) > 1 and len(set(series[:-1])) > 1
        pools[name] = dict(active=sum(x > 0 for x in series), peak=max(series),
                           adjacent_r=statistics.correlation(series[1:], series[:-1]) if varying else None)
    for arm in ARMS:
        seq = [r[arm] for r in rows]
        summary = totals[first, arm]
        lag = summary["lag"]
        if lag != 4 or [x["lag"] for x in seq] != [0]*lag + [lag]*(n-lag):
            raise ValueError("different feedback horizon")
        expected = dict(frames=n, needed=n*8, cold_retries=sum(x["retries"] for x in seq[:lag]),
                        warm_retries=sum(x["retries"] for x in seq[lag:]),
                        retries=sum(x["retries"] for x in seq), triangles=sum(x["triangles"] for x in seq),
                        overflow_frames=sum(x["retries"] > 0 for x in seq),
                        peak_frame_charge=max(x["charge"] for x in seq),
                        mean_initial=sum(x["initial"] for x in seq)//n)
        if any(summary[k] != v for k, v in expected.items()) or summary["views"] < n*8:
            raise ValueError("gate totals do not match the trace")
    comparisons = {}
    for recycle in (0, 1):
        a, b = (recycle, 0), (recycle, 1)
        comparisons["recycled" if recycle else "stored"] = dict(
            before=totals[first, a], after=totals[first, b],
            upfront_increases=sum(r[b]["initial"] > r[a]["initial"] for r in rows),
            retries=compare(first, [r[a]["retries"] for r in rows], [r[b]["retries"] for r in rows]))
    return dict(first=first, positions=n, pools=pools, comparisons=comparisons)


def _read(root, host, *, require_steps=True):
    summary = json.loads((root / "summary.json").read_text())
    cases = {"n4-view3d-forecast": (320, 180, [(217, 100), (117, 100)]),
             "n4-view3d-capacity": (3840, 2160, [(195, 16)])}
    node, = (n for n in summary["nodes"] if n["job"] in cases and n["host"] == host)
    if (node["status"] != "pass" or summary["dirty"] is not False
            or summary["changed_during_run"] is not False or summary["gate_errors"]):
        raise ValueError("need a clean, completed gate job")
    job = node["job"]
    w, h, phases = cases[job]
    frames, totals = defaultdict(dict), {}
    log = _unsplice((root / host / job / "log.txt").read_text())
    for line in log.splitlines():
        if not line.startswith(("forecast frame=", "forecast final ")):
            continue
        row = _fields(line)
        arm = row["recycle"], row["aware"]
        if "frame" in row:
            group, key = frames[row["frame"]], arm
            row["pools"] = tuple(map(int, line.split(" demand=")[1].rstrip(",").split(",")))
        else:
            group, key = totals, (row["first"], arm)
        if key in group:
            raise ValueError("duplicate gate observation")
        group[key] = row
    if (set(frames) != {i for f, count in phases for i in range(f, f+count)}
            or set(totals) != {(f, arm) for f, _ in phases for arm in ARMS}):
        raise ValueError("unexpected or incomplete gate range")
    # Earlier forecast runs recorded only maxima. Never accept a partial set of steps.
    reports = accepted(log, frames) if require_steps or 'accepted frame=' in log else None
    return reports, log, dict(provenance="mechanism counts only", job=job, commit=summary["commit"], host=host,
                extent=[w, h], execution="serial, lag four", independent_scenes=1,
                phases=[_phase(first, count, frames, totals) for first, count in phases])


def _unsplice(log):
    # Stderr can interrupt a buffered stdout write even between two digits.
    return re.sub(r"\[gpu\]\[metal\] delivery: \d+ delivered in the last [0-9.]+ s, "
                  r"through serial \d+; \d+ outstanding\n", "", log)


def _steps(raw):
    return [list(map(int, step.removesuffix(",").split(","))) for step in raw.removesuffix(";").split(";")]


def accepted(log, frames):
    result = {}
    for line in _unsplice(log).splitlines():
        if not line.startswith("accepted frame="):
            continue
        frame, raw = line.removeprefix("accepted frame=").split(" steps=")
        key = int(frame)
        if key not in frames or key in result:
            raise ValueError("unexpected or duplicate accepted position")
        steps = list(map(tuple, _steps(raw)))
        if len(steps) != 8 or any(len(step) != len(_names(len(steps[0]))) or min(step) < 0 for step in steps):
            raise ValueError("invalid per-step demand")
        if tuple(map(max, zip(*steps))) != frames[key][0, 0]["pools"]:
            raise ValueError("accepted demand disagrees with summary")
        result[key] = steps
    if result.keys() != frames.keys():
        raise ValueError("missing accepted demand")
    return result


def pressure(root, host):
    return _read(root, host, require_steps=False)[2]


def transfer_counts(small, large):
    if not large or not large.keys() <= small.keys():
        raise ValueError("missing lower-resolution counterpart")
    pairs = [pair for frame in sorted(large) for pair in zip(small[frame], large[frame], strict=True)]
    pools = {}
    for k, name in enumerate(_names(len(pairs[0][0]))):
        x, y = zip(*((a[k], b[k]) for a, b in pairs))
        pools[name] = dict(total_320=sum(x), total_4k=sum(y), peak_320=max(x), peak_4k=max(y),
                           ratio_of_totals=sum(y)/sum(x) if sum(x) else None,
                           ratio_to_area_scaling=sum(y)/(144*sum(x)) if sum(x) else None,
                           only_320=sum(i > 0 and not j for i, j in zip(x, y)),
                           only_4k=sum(j > 0 and not i for i, j in zip(x, y)))
    return dict(positions=len(large), paired_views=len(pairs), pools=pools)


def transfer(forecast, capacity):
    """These two pins share producer and generator trees; the test harness and readbacks differ."""
    small, lo, a = _read(forecast, "mac")
    large, hi, b = _read(capacity, "mac")
    if (a["commit"] != "f83064e499f8eb903c4159bad65cf2a4564c45e5" or
            b["commit"] != "12fd49f40f72fdfa91a7b669b0281cbef2a8282d" or
            a["extent"] != [320, 180] or b["extent"] != [3840, 2160]):
        raise ValueError("need the reviewed W-3d movers pins and extents")
    device, = re.findall(r"^\[gpu-battery\] metal: device .+$", lo, flags=re.MULTILINE)
    if [device] != re.findall(r"^\[gpu-battery\] metal: device .+$", hi, flags=re.MULTILINE):
        raise ValueError("different device or driver")
    return dict(provenance="selected W-3d pressure range, accepted demand only",
                commits=[a["commit"], b["commit"]], device=device, first=min(large), last=max(large),
                pixel_ratio=144, **transfer_counts(small, large))


def _paired(rows):
    if not rows or len({r["frame"] for r in rows}) != len(rows):
        raise ValueError("missing or duplicate position")
    result = []
    for key in ("low", "high"):
        frames = {r["frame"]: r[key] for r in rows}
        for steps in frames.values():
            if len(steps) != 8 or any(len(s) != len(_names(len(steps[0]))) or
                                      any(type(n) is not int or n < 0 for n in s) for s in steps):
                raise ValueError("invalid paired view")
        result.append(frames)
    return result


def predict(calibration, later):
    """Test each earlier ratio of totals on later views. Not a capacity recommendation."""
    rates = transfer_counts(*_paired(calibration))["pools"]
    low, high = _paired(later)
    if low.keys() & {r["frame"] for r in calibration}:
        raise ValueError("calibration and later positions overlap")
    result = {}
    for i, name in enumerate(rates):
        num, den = rates[name]["total_4k"], rates[name]["total_320"]
        pairs = [(a[i], b[i]) for f in low for a, b in zip(low[f], high[f], strict=True)]
        total = sum(y for x, y in pairs)
        # Keep the sign test exact even for ratios with no finite binary representation.
        errors = [num*x - den*y for x, y in pairs]
        result[name] = dict(observed_total=total,
                            predicted_total=sum(num*x for x, y in pairs)/den if den else None,
                            absolute_error_over_demand=sum(map(abs, errors))/(den*total) if den and total else None,
                            underpredicted_views=sum(e < 0 for e in errors) if den else None)
    return result


def _policy_rows(root, original):
    # Extent is not in individual rows and positions recur. Accept only this reviewed run.
    summary = json.loads((root / "summary.json").read_text())
    job = "n4-view3d-policy"
    raw = (root / "mac" / job / "log.txt").read_bytes()
    node, = (n for n in summary["nodes"] if n["job"] == job and n["host"] == "mac")
    if (summary["commit"] != "5dcb597e2dc26ec3e6d7bce4c2dc20b1c7a10f18"
            or node["status"] != "pass" or summary["dirty"] is not False
            or summary["changed_during_run"] is not False or summary["gate_errors"]
            or hashlib.sha256(raw).hexdigest() != "5987d17286305e943a7f828ad7815745b4f3c43366af3ce3537895d20174a46f"):
        raise ValueError("need the completed, audited Metal policy run")
    _, small, large, repeat = re.split(r"^policy first=", _unsplice(raw.decode()), flags=re.MULTILINE)

    def phase(log, first, n, high):
        if not log.startswith(f"{first} frames={n} device_color_only={int(high)}\n"):
            raise ValueError("wrong policy phase")
        rows = re.findall(r"^accepted frame=(\d+) steps=(.+)$", log, flags=re.MULTILINE)
        if [int(f) for f, _ in rows] != list(range(first, first+n)):
            raise ValueError("incomplete policy demands")
        return {int(f): _steps(raw) for f, raw in rows}

    lo, hi = phase(small, 317, 100, False), phase(large, 317, 12, True)
    if phase(repeat, 195, 4, True) != {r["frame"]: r["high"] for r in original[:4]}:
        raise ValueError("4K repeat disagrees with original")
    return [dict(frame=f, low=lo[f], high=hi[f]) for f in sorted(hi)]


def replication(root=None):
    def read(name):
        return [json.loads(line) for line in Path(__file__).with_name(name).read_text().splitlines()]
    old, new = read("movers.jsonl"), read("movers-later.jsonl")
    if ([r["frame"] for r in old] != list(range(195, 211))
            or [r["frame"] for r in new] != list(range(317, 329))
            or (root is not None and _policy_rows(root, old) != new)):
        raise ValueError("incorrect matched positions or demand")
    return dict(provenance="later W-3d positions, same scene, counts only",
                first=317, last=328, checked_policy_log=root is not None,
                prediction=predict(old, new), **transfer_counts(*_paired(new)))
