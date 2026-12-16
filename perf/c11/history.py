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


def _replay(directory, *, clocks=False):
    keys = "workload backend view transparency sync slots width height frames steps entity profile".split()
    groups = defaultdict(list)
    for n in (1, 2):
        for row in checked(directory / f"w3d-take{n}", "replay.jsonl"):
            key = tuple(row[k] for k in keys)
            if row["validation"] or row["backend_messages"] or len(groups[key]) != n - 1:
                raise ValueError("invalid C1 replay take")
            groups[key].append(row)
    for key, rows in groups.items():
        if len(rows) != 2:
            raise ValueError("unmatched C1 replay take")
        result = dict(zip(keys, key), host=directory.name, ms_per_frame=[r["ms_per_frame"] for r in rows])
        if clocks:
            if any(not r["profile"] or r["gpu_missing"] or r["gpu_measured"] != r["frames"]
                   or r["renders"] != r["frames"] for r in rows):
                raise ValueError("incomplete C1 GPU timestamps")
            result["gpu_ms_median"] = [r["gpu_ms_median"] for r in rows]
        yield result


def _matched(rows, axes, levels):
    groups = defaultdict(dict)
    for row in rows:
        fixed = tuple((k, v) for k, v in row.items() if k not in (*axes, "ms_per_frame", "gpu_ms_median"))
        level = tuple(row[k] for k in axes)
        if level in groups[fixed]:
            raise ValueError("duplicate replay treatment")
        groups[fixed][level] = row
    for fixed, group in groups.items():
        if set(group) != set(levels):
            raise ValueError("incomplete replay matrix")
        yield dict(fixed), group[levels[0]], group[levels[1]]


def replay_audit():
    """Retrospective prediction on the second take, not unprofiled delivery."""
    rows = [r for host in ("mini", "palladion-l4") for r in _replay(TAKES / host, clocks=True)]
    choices = []
    paired = (r for r in rows if r["sync"] == "derived" and (r["workload"] == "f12" or r["steps"] == 8))
    for fixed, one, three in _matched(paired, ("slots",), ((1,), (3,))):
        def choice(field):
            return [1 if x < y else 3 if x > y else None
                    for x, y in zip(one[field], three[field], strict=True)]

        gpu = choice("gpu_ms_median")
        wall1, wall3 = one["ms_per_frame"], three["ms_per_frame"]
        # Choose on take 1 only. Price it against both durations in take 2.
        cost = {1: wall1[1], 3: wall3[1]}
        extra = (cost[gpu[0]] - min(cost.values())) * fixed["frames"] if gpu[0] is not None else None
        choices.append(dict(fixed, gpu_median_ms_1=one["gpu_ms_median"], gpu_median_ms_3=three["gpu_ms_median"],
                            wall_ms_1=wall1, wall_ms_3=wall3, gpu_choice=gpu,
                            wall_choice=choice("ms_per_frame"), extra_ms=extra))
    area = []
    full = (r for r in rows if r["workload"] == "W-3d" and r["steps"] == 8)
    for fixed, low, high in _matched(full, ("width", "height"), ((1920, 1080), (3840, 2160))):
        repeat, actual = high["ms_per_frame"]
        area.append(dict(fixed, predicted_ms=4*low["ms_per_frame"][0], repeat_ms=repeat, actual_ms=actual))
    if len(choices) != 9 or len(area) != 9:
        raise ValueError("unexpected C1 replay coverage")
    return dict(provenance="C1 profiled warm replay, not file delivery", in_flight=choices, area_projection=area)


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
