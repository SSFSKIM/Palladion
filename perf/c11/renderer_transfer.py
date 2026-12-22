"""Does the new renderer's lead on the shots it was tuned on carry over to shots nobody tuned? See renderer-transfer.md."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import shutil
from statistics import mean, median
import subprocess
import sys

import numpy as np

from . import parts, suite
from .evidence import digest, require

# cpp/render/source/tests/video.py's SHOTS: what the new renderer's authors have measured and optimized on.
TUNED = ("linearity_native", "recap_native", "projectile_native", "illustration")
RULES = ("one_ratio", "two_costs")
RENDERERS = ("today", "core")
# One file from a started program, or one of many from a program that keeps its encoder open. Today's opens one per file.
CLOCKS = ("fps_with_session", "fps")


def panel():
    """Every development 2D timeline, its native cut where it has one."""
    names = [n for n in suite.SHOTS if n not in suite.NATIVE_CUTS.values()] + list(suite.NATIVE_CUTS)
    shots = parts._shots(names)
    return dict(tuning={n: shots[n] for n in TUNED}, untouched={n: s for n, s in shots.items() if n not in TUNED})


def _times(report, clock):
    """Seconds of every file by one of encoded.py's clocks. Neither counts Python, the build or the device's start."""
    require(report["whole"], "need whole videos")
    result = {}
    for size, data in report["sizes"].items():
        result[size] = {}
        for shot, rows in data["rows"].items():
            core = [r for r in rows if r.startswith("core-")]
            require(len(core) == 1 and "reuse" in rows, "need today's renderer and one setting of the new one")
            n = report["shots"][shot]["frames"]
            blocks = [[n/s[clock] for s in rows[r]["samples"]] for r in ("reuse", core[0])]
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


def forecast(tuning, targets, clock):
    """`targets`: {shot: {frames, runs, package}}, from a CPU build. Freeze this before a target is timed anywhere."""
    lengths = _lengths(_videos(tuning))
    require(len(lengths) >= 3 and targets, "need three tuning shots and a target")
    require(not lengths.keys() & targets.keys(), "a target was tuned on")
    result = dict(clock=clock, tuning=digest(tuning), targets=targets, costs={}, sizes={},
                  tuning_speedup={})
    for size, shots in _times(tuning, clock).items():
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


def score(frozen, report, origins, failed=()):
    body = {k: v for k, v in frozen.items() if k != "sha256"}
    require(digest(body) == frozen["sha256"], "the forecast changed after it was frozen")
    require(sorted([*report["shots"], *failed]) == sorted(frozen["targets"]), "need every forecast shot and no other")
    require(all(v == frozen["targets"][k] for k, v in _videos(report).items()), "another timeline or package")
    times = _times(report, frozen["clock"])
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
        result[size] = dict(shots=rows, failed=sorted(failed), origins=len({origins[s] for s in rows}),
                            speedup=sum(r["today"] for r in rows.values())/sum(r["core"] for r in rows.values()),
                            tuning_speedup=frozen["tuning_speedup"][size],
                            slower=sorted(s for s, r in rows.items() if r["winner"] == "today"),
                            undecided=sorted(s for s, r in rows.items() if r["winner"] is None), forecasts=checks)
    return result


def _merge(reports):
    """encoded.py's reports of single shots, as one."""
    first = next(iter(reports.values()))
    require(all(r["cpus"] == first["cpus"] and r["sizes"].keys() == first["sizes"].keys() for r in reports.values()),
            "the parts differ in machine or size")
    return dict(whole=all(r["whole"] for r in reports.values()), cpus=first["cpus"],
                shots={k: r["shots"][k] for k, r in reports.items()},
                sizes={size: dict(rows={k: r["sizes"][size]["rows"][k] for k, r in reports.items()}) for size in first["sizes"]})


def outcome(code, log, folder):
    """Why encoded.py rejected a shot, or None. Raises when it was stopped or never began, so that the part is run again."""
    if code < 0 or (code and not folder.exists()):
        raise RuntimeError(f"encoded.py did not run to its end: exit {code}: {log[-500:]}")
    return (log.strip().splitlines() or [f"exit {code}"])[-1] if code else None


def _settle(path, value):
    """Write it once. A restart must come to the same."""
    if not path.exists():
        _create(path, value)
    return json.loads(path.read_bytes()) == json.loads(json.dumps(value))


def sitting(out, shots, inputs, run, conditions):
    """The tuned shots, the forecast, then the others, one part a shot. A dropped run goes on where it stopped, under the
    same conditions alone. `run(shot, folder)` fills the folder, or says why the shot was rejected."""
    def group(name):
        reports, failed = {}, []
        for shot in shots[name]:
            folder = out/name/shot
            if not (folder/"part.json").exists():
                shutil.rmtree(folder, ignore_errors=True)  # an unfinished part of this same run
                folder.parent.mkdir(exist_ok=True)
                failure = run(shot, folder)
                for movie in folder.glob("*.mp4"):
                    movie.unlink()
                _create(folder/"part.json", dict(failure=failure))
            if failure := json.loads((folder/"part.json").read_bytes())["failure"]:
                require(name != "tuning", f"a tuned shot failed: {shot}: {failure}")
                failed.append(shot)
            else:
                reports[shot] = json.loads((folder/"summary.json").read_bytes())
        require(reports, f"every shot failed: {', '.join(failed)}")
        return _merge(reports), failed

    require(_settle(out/"conditions.json", conditions), "the parts so far have another boot, size or number of blocks")
    tuning, _ = group("tuning")
    require(_videos(tuning) == inputs["tuning"], "not the tuned packages that were checked")
    frozen = {clock: forecast(tuning, inputs["untouched"], clock) for clock in CLOCKS}
    require(_settle(out/"forecast.json", frozen), "another forecast")
    print("forecast", digest(frozen), flush=True)
    report, failed = group("untouched")
    origins = {k: s["project"] for k, s in shots["untouched"].items()}
    result = {clock: score(f, report, origins, failed) for clock, f in frozen.items()}
    require(_settle(out/"score.json", result), "another score")
    return result


def _build(shot, out):
    """The package, checked as the suite does."""
    with suite.private_build(shot) as (root, script, env):
        info, _ = suite._build(shot, script, root/"package", env)
        path = out/f"{shot['name']}.pldn"
        shutil.copyfile(root/"package/scene.pldn", path)
    return path, dict(frames=info["positions"], runs=info["runs"], package=info["package_hash"])


def cover(shots, out, *, size=(320, 180), settings=((2, 4), (4, 16)), jobs=3):
    """Every frame of every shot through the new renderer on lavapipe, validated. Correctness and refusals, never a rate."""
    sys.path.insert(0, str(suite.ROOT/"cpp/render/source/tests"))
    import rate
    out.mkdir()
    env = dict(rate.environment(True, out), **rate.lavapipe())

    def one(shot):
        path, video = _build(shot, out)
        hashes, failure = set(), None
        for pool, window in settings:
            got = out/f"{shot['name']}-{pool}x{window}.json"
            cmd = [suite.BIN/"pld-source-2d", path, got, *map(str, (video["frames"], *size)), "verify", "cpu",
                   *map(str, (pool, window, rate.QUEUE_MS))]
            done = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=3600)
            got.with_suffix(".log").write_text(done.stdout)
            if done.returncode:
                failure = (done.stdout.strip().splitlines() or [f"exit {done.returncode}"])[-1]
                break
            row = json.loads(got.read_text())
            require((row["package"], row["count"], row["drawn"]) == (video["package"], video["frames"], video["frames"]),
                    f"{shot['name']}: not the whole video")
            hashes.add(row["hash"])
        print(shot["name"], failure or f"{len(hashes)} picture stream(s)", flush=True)
        return dict(video, failure=failure, streams=len(hashes))

    with ThreadPoolExecutor(jobs) as pool:
        return dict(zip(shots, pool.map(one, shots.values()), strict=True))


def _create(path, value):
    """Whole or not at all, and never over another."""
    whole = path.with_suffix(".tmp")
    whole.write_text(json.dumps(value, indent=1) + "\n")
    os.link(whole, path)
    whole.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    listing = commands.add_parser("shots", help="names, for encoded.py --shots")
    listing.add_argument("part", choices=("tuning", "untouched"))
    covering = commands.add_parser("cover", help="on a CPU, before the device run")
    covering.add_argument("directory", type=Path, help="fresh, for packages and logs")
    covering.add_argument("output", type=Path, help="inputs.json")
    covering.add_argument("--jobs", type=int, default=3)
    sit = commands.add_parser("sitting", help="on a booked device; again after a drop, with the same directory")
    sit.add_argument("inputs", type=Path, help="cover's inputs.json")
    sit.add_argument("directory", type=Path)
    sit.add_argument("--blocks", type=int, default=4)
    sit.add_argument("--size", action="append", help="WIDTHxHEIGHT, as encoded.py's")
    args = parser.parse_args()
    if args.command == "shots":
        print(*panel()[args.part])
    elif args.command == "cover":
        parts_ = panel()
        got = cover({k: s for part in parts_.values() for k, s in part.items()}, args.directory, jobs=args.jobs)
        _create(args.output, {part: {k: got[k] for k in shots} for part, shots in parts_.items()})
        bad = [k for k, v in got.items() if v["failure"] or v["streams"] != 1]
        if bad:
            sys.exit(f"refused or unstable: {' '.join(bad)}")
    else:
        inputs = {part: {k: {f: v[f] for f in ("frames", "runs", "package")} for k, v in videos.items()}
                  for part, videos in json.loads(args.inputs.read_bytes()).items()}

        def run(shot, folder):
            log = folder.with_suffix(".log")
            cmd = [sys.executable, "-u", suite.ROOT/"cpp/render/source/tests/encoded.py", folder, "--shots", shot,
                   "--blocks", str(args.blocks), *(f"--size={size}" for size in args.size or ())]
            with log.open("w") as f:
                code = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, cwd=suite.ROOT).returncode
            print(shot, "exit", code, flush=True)
            return outcome(code, log.read_text(), folder)

        args.directory.mkdir(exist_ok=True)
        conditions = dict(boot=Path("/proc/sys/kernel/random/boot_id").read_text().strip(), blocks=args.blocks, sizes=args.size or [])
        result = sitting(args.directory, panel(), inputs, run, conditions)
        for clock, sizes in result.items():
            for size, r in sizes.items():
                print(clock, size, json.dumps({k: v for k, v in r.items() if k != "shots"}))


if __name__ == "__main__":
    main()
