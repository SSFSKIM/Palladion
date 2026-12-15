"""N4 forecast/capacity gate adapter. These validated logs can only establish work counts."""
import json
import re
import statistics
from collections import defaultdict
from itertools import product

POOLS = ("nodes", "edges", "tail32", "tail128", "tail512", "tail4096")
ARMS = set(product(range(2), repeat=2))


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
    for name, series in zip(POOLS, zip(*(r[0, 0]["pools"] for r in rows), strict=True), strict=True):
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


def pressure(root, host):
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
    for line in (root / host / job / "log.txt").read_text().splitlines():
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
    return dict(provenance="mechanism counts only", job=job, commit=summary["commit"], host=host,
                extent=[w, h], execution="serial, lag four", independent_scenes=1,
                phases=[_phase(first, count, frames, totals) for first, count in phases])
