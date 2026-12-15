"""Read-only C1 recomposition adapter. Preserve take order, units and endpoint distinctions.

These are historical controls, never a paired arm. Selection follows the Record in
perf/baselines/c1-recomposition/README.md; neither the validation runs, pre-bytecode
edit rows nor the unstable cache parameter sweep stand for the default path.
"""
import hashlib
import json
from collections import defaultdict
from pathlib import Path
from statistics import median

TAKES = Path(__file__).resolve().parents[1] / "baselines/c1-recomposition/takes"


def checked(take, name):
    data = (take / name).read_bytes()
    sums = (take / "SHA256SUMS").read_text().splitlines()
    if f"{hashlib.sha256(data).hexdigest()}  {name}" not in sums:
        raise ValueError(f"C1 checksum failure: {take.name}/{name}")
    if name.endswith(".jsonl"):
        return [json.loads(line) for line in data.splitlines() if line.strip()]
    return json.loads(data)


def _replay(directory):
    keys = "workload backend view transparency sync slots width height frames steps entity profile".split()
    groups = defaultdict(list)
    for n in (1, 2):
        for row in checked(directory / f"w3d-take{n}", "replay.jsonl"):
            key = tuple(row[k] for k in keys)
            if row["validation"] or row["backend_messages"] or len(groups[key]) != n - 1:
                raise ValueError("invalid C1 replay take")
            groups[key].append(row["ms_per_frame"])
    for key, times in groups.items():
        if len(times) != 2:
            raise ValueError("unmatched C1 replay take")
        yield dict(zip(keys, key), host=directory.name, ms_per_frame=times)


def _edits(directory):
    # Rule 6: keep the least disturbed take, not the fastest time.
    stolen = {"foundation_seams-curve": 4, "expr_surface-exprir": 4, "vertex_form": 5}
    linux = directory.name == "palladion-l4"
    takes = (4, 5) if linux else (1, 2)
    for case in ("foundation_seams", "foundation_seams-curve", "vertex_form", "vertex_form-curve",
                 "expr_surface", "expr_surface-exprir"):
        seconds = {}
        for n in takes:
            row = checked(directory / f"edit-take{n}", f"edit-{case}/editloop.json")
            seconds[n] = median(run["total"] for run in row["runs"])
        reported = stolen.get(case, 5) if linux else 2
        yield dict(host=directory.name, case=case, median_s=seconds, reported_take=reported,
                   disturbed=linux and case in stolen, reported_s=seconds[reported])


def _cache(directory):
    for case in ("foundation_seams", "vertex_form"):
        rows = [checked(directory / f"fixture-take{n}", f"cost-{case}.json")
                for n in range(1, 4 if directory.name == "palladion-l4" else 3)]
        if any(r["validation"] for r in rows):
            raise ValueError("validated C1 cache take")
        yield dict(host=directory.name, case=case, preset=rows[0]["preset"], frames=rows[0]["frames"],
                   ms_per_frame=[r["ms_per_frame"] for r in rows])


def _media(directory):
    groups = defaultdict(lambda: [[], []])
    keys = ("path", "size", "in_flight", "frames")
    for n in (1, 2):
        for row in checked(directory / f"media-take{n}", "media.jsonl"):
            if not row["ok"]:
                raise ValueError("failed C1 sink")
            if row["timed"]:
                groups[tuple(row[k] for k in keys)][n-1].append(row["fps_end_to_end"])
    for key, runs in groups.items():
        if any(len(v) != 3 for v in runs):
            raise ValueError("partial C1 sink take")
        yield dict(zip(keys, key), host=directory.name, reps=3, fps_end_to_end=list(map(median, runs)))


def baseline():
    hosts = [TAKES / host for host in ("mini", "palladion-l4")]
    expressions = []
    for d in hosts:
        summaries = []
        for n in (1, 2):
            rows = checked(d / f"expr-take{n}", "expr.jsonl")
            summary, = (x for x in rows if x["event"] == "summary")
            summaries.append({k: v for k, v in summary.items() if "median" in k})
        expressions.append(dict(host=d.name, medians=summaries))
    return {
        "provenance": "C1 baseline",
        "source": "perf/baselines/c1-recomposition/README.md",
        "frame_replay": [r for d in hosts for r in _replay(d)],
        "frame_cache": [r for d in hosts for r in _cache(d)],
        "edit_to_sheet": [r for d in hosts for r in _edits(d)],
        "synthetic_sink": list(_media(hosts[0])),
        "expressions": expressions,
    }
