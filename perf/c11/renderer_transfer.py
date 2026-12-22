"""Does the new renderer's lead on the shots it was tuned on carry over to shots nobody tuned? See renderer-transfer.md."""
import argparse
import json
from pathlib import Path
from statistics import mean, median

import numpy as np

from . import parts, suite
from .evidence import digest, require

# cpp/render/source/tests/video.py's SHOTS: what the new renderer's authors have measured and optimized on.
TUNED = ("linearity_native", "recap_native", "projectile_native", "illustration")
RULES = ("one_ratio", "two_costs")
RENDERERS = ("today", "core")


def panel():
    """Every development 2D timeline, its native cut where it has one."""
    names = [n for n in suite.SHOTS if n not in suite.NATIVE_CUTS.values()] + list(suite.NATIVE_CUTS)
    shots = parts._shots(names)
    return dict(tuning={n: shots[n] for n in TUNED}, untouched={n: s for n, s in shots.items() if n not in TUNED})


def _times(report):
    """Seconds of every file: opening the encoder, the stream and closing it."""
    require(report["whole"], "need whole videos")
    result = {}
    for size, data in report["sizes"].items():
        result[size] = {}
        for shot, rows in data["rows"].items():
            core = [r for r in rows if r.startswith("core-")]
            require(len(core) == 1 and "reuse" in rows, "need today's renderer and one setting of the new one")
            n = report["shots"][shot]["frames"]
            blocks = [[n/s["fps_with_session"] for s in rows[r]["samples"]] for r in ("reuse", core[0])]
            require(len(blocks[0]) == len(blocks[1]) >= 2, "need paired blocks")
            result[size][shot] = dict(zip(RENDERERS, blocks, strict=True))
        require(result[size].keys() == report["shots"].keys(), "incomplete size")
    return result


def _videos(report):
    return {k: {f: s[f] for f in ("frames", "runs", "package")} for k, s in report["shots"].items()}


def _lengths(videos):
    return {k: (v["frames"], v["runs"]) for k, v in videos.items()}


def _two_costs(lengths, seconds):
    """Least relative error of seconds = positions*a + runs*b, neither below zero."""
    y = np.array(seconds)
    x = np.array(lengths, float)/y[:, None]
    best = None
    for used in ([0, 1], [0], [1]):
        part, *_ = np.linalg.lstsq(x[:, used], np.ones(len(y)), rcond=None)
        if (part < 0).any():
            continue
        costs = np.zeros(2)
        costs[used] = part
        error = float(((x @ costs - 1)**2).sum())
        if best is None or error < best[0]:
            best = error, costs
    return best[1].tolist()


def forecast(tuning, targets):
    """`targets`: {shot: {frames, runs, package}}, from a CPU build. Freeze this before a target is timed anywhere."""
    lengths = _lengths(_videos(tuning))
    require(len(lengths) >= 3 and targets, "need three tuning shots and a target")
    require(not lengths.keys() & targets.keys(), "a target was tuned on")
    result = dict(tuning=digest(tuning), targets=targets, costs={}, sizes={},
                  tuning_speedup={})
    for size, shots in _times(tuning).items():
        costs = {}
        for renderer in RENDERERS:
            seconds = [median(shots[s][renderer]) for s in lengths]
            costs[renderer] = dict(one_ratio=[sum(seconds)/sum(n for n, _ in lengths.values()), 0.0],
                                   two_costs=_two_costs(list(lengths.values()), seconds))
        result["costs"][size] = costs
        result["tuning_speedup"][size] = costs["today"]["one_ratio"][0]/costs["core"]["one_ratio"][0]
        result["sizes"][size] = {shot: {rule: {r: n*costs[r][rule][0] + runs*costs[r][rule][1] for r in RENDERERS}
                                        for rule in RULES} for shot, (n, runs) in _lengths(targets).items()}
    result["sha256"] = digest(result)
    return result


def _by_origin(values, origins):
    groups = {}
    for shot, value in values.items():
        groups.setdefault(origins[shot], []).append(value)
    return mean(mean(v) for v in groups.values())


def score(frozen, report, origins):
    body = {k: v for k, v in frozen.items() if k != "sha256"}
    require(digest(body) == frozen["sha256"], "the forecast changed after it was frozen")
    require(report["shots"].keys() == frozen["targets"].keys(), "need every forecast shot and no other")
    require(_videos(report) == frozen["targets"], "another timeline or package")
    times = _times(report)
    require(times.keys() == frozen["sizes"].keys(), "need every forecast size")
    result = {}
    for size, shots in times.items():
        rows, faster = {}, {}
        for shot, blocks in shots.items():
            ahead = {t > c for t, c in zip(blocks["today"], blocks["core"], strict=True)}
            seconds = {r: median(blocks[r]) for r in RENDERERS}
            faster[shot] = "core" if seconds["today"] > seconds["core"] else "today"
            rows[shot] = dict(seconds, speedup=seconds["today"]/seconds["core"],
                              winner=faster[shot] if len(ahead) == 1 else None)
        checks = {}
        for rule in RULES:
            guess = {s: frozen["sizes"][size][s][rule] for s in rows}
            pick = {s: "core" if g["today"] > g["core"] else "today" for s, g in guess.items()}
            checks[rule] = dict(
                time_error=_by_origin({s: mean(abs(g[r]/rows[s][r] - 1) for r in RENDERERS) for s, g in guess.items()}, origins),
                speedup_error=_by_origin({s: abs(g["today"]/g["core"]/rows[s]["speedup"] - 1) for s, g in guess.items()}, origins),
                wrong_winner=sorted(s for s in rows if rows[s]["winner"] and pick[s] != rows[s]["winner"]),
                extra_seconds=sum(rows[s][pick[s]] - min(rows[s][r] for r in RENDERERS) for s in rows))
        result[size] = dict(shots=rows, origins=len({origins[s] for s in rows}),
                            speedup=sum(r["today"] for r in rows.values())/sum(r["core"] for r in rows.values()),
                            tuning_speedup=frozen["tuning_speedup"][size],
                            slower=sorted(s for s, r in rows.items() if r["winner"] == "today"),
                            undecided=sorted(s for s, r in rows.items() if r["winner"] is None), forecasts=checks)
    return result


def _create(path, value):
    with path.open("x") as f:
        f.write(json.dumps(value, indent=1) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    listing = commands.add_parser("shots", help="names, for encoded.py --shots")
    listing.add_argument("part", choices=("tuning", "untouched"))
    freeze = commands.add_parser("forecast")
    freeze.add_argument("tuning", type=Path, help="encoded.py's summary.json of the tuned shots")
    freeze.add_argument("targets", type=Path, help="inputs.json: {shot: {frames, runs, package}}")
    freeze.add_argument("output", type=Path)
    judge = commands.add_parser("score")
    judge.add_argument("forecast", type=Path)
    judge.add_argument("untouched", type=Path, help="encoded.py's summary.json of the other shots")
    judge.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.command == "shots":
        print(*panel()[args.part])
    elif args.command == "forecast":
        result = forecast(json.loads(args.tuning.read_bytes()), json.loads(args.targets.read_bytes()))
        _create(args.output, result)
        print(result["sha256"])
    else:
        origins = {k: s["project"] for k, s in panel()["untouched"].items()}
        result = score(json.loads(args.forecast.read_bytes()), json.loads(args.untouched.read_bytes()), origins)
        _create(args.output, result)
        for size, r in result.items():
            print(size, json.dumps({k: v for k, v in r.items() if k != "shots"}))


if __name__ == "__main__":
    main()
