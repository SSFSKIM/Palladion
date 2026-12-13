"""C3 V7's lift 1, timed: what a frame of a reveal costs by `pld-ir keys` (the evaluation, the
snapshot and the frame key; one thread, PALLADION_SELF_CHECK=0), at 1 and 8 shutter steps, and
what loading the package and creating its evaluator costs, for two or more trees side by side,
over the arms of path_reveal.py.

Each `--pld-ir label=<tree>/build/release/cpp/ir/pld-ir` names a tree: its own SDK writes each
arm's wire and its own palladiond builds the package (typeset and layout included), under a
runtime directory of this run's own, so a tree's binary reads the package its tree wrote. The
wires are compared with schema_version's four bytes zeroed (`wire_identical`), and two trees
that built the same package bytes must give the same snapshot hashes at every frame.

Per frame is (median over runs of the time of frames 0..F - median over runs of the time of
frame 0 alone) / F, a difference of medians (static_paths' method), F being the reveal's frames
after frame 0; trees alternate within each run. Prepare is the time of `keys --frames 0:0` (read, full verification, the evaluator's
creation, no frame), the median of `--prep-runs` runs, interleaved likewise. The timed part runs
under the machine's measurement lock (tools/measure), with the load average beside it.
`--check` builds every arm in every tree once, untimed and without the lock.

From a checkout root, inside tools/env, with each tree's release build (pld-ir, palladiond,
pld-measure):

    python3 perf/workloads/path_reveal/measure.py --pld-ir before=<trunk>/build/release/cpp/ir/pld-ir \\
        --pld-ir after=build/release/cpp/ir/pld-ir [--arm NAME]... [--check]
"""

from __future__ import annotations

import argparse
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SCENE = Path(__file__).with_name("path_reveal.py")
sys.path.insert(0, str(SCENE.parent))
from path_reveal import ARMS  # noqa: E402  (the arm names; this imports the running checkout's SDK, which writes nothing)


def tree_env(pld_ir: Path, runtime: Path) -> dict:
    tree = pld_ir.resolve().parents[4]
    runtime.mkdir(mode=0o700, parents=True, exist_ok=True)
    return dict(os.environ, PYTHONPATH=str(tree / "python"), PALLADION_RUNTIME_DIR=str(runtime),
                PALLADION_DAEMON=str(tree / "build/release/bin/palladiond"),
                PALLADION_TYPESET_TOOL=str(tree / "build/release/bin/pld-measure"), PALLADION_SELF_CHECK="0")


def packages(builds: dict, arms: tuple, tmp: Path) -> tuple[dict, dict]:
    """Each tree's package of each arm, and what its build printed."""
    built, info = {}, {}
    # A site names its script by its path in the SDK's repository, else by its name: run from one
    # place outside every tree, the script is named alike in every tree's wire.
    scene = tmp / SCENE.name
    scene.write_bytes(SCENE.read_bytes())
    for n, (label, exe) in enumerate(builds.items()):
        out = tmp / f"t{n}"
        out.mkdir()
        # A runtime directory named by position, not label: the daemon's socket path stays inside
        # the 103 bytes macOS allows.
        env = tree_env(Path(exe), tmp / f"r{n}")
        failed = None
        try:
            for arm in arms:
                run = subprocess.run([sys.executable, str(scene), str(out), arm, "--package", exe], env=env, cwd=tmp,
                                     capture_output=True, text=True)
                if run.returncode:
                    failed = f"{label} {arm}: the build failed:\n{run.stderr[-3000:]}"
                    break
                info[label, arm] = json.loads(run.stdout.splitlines()[-1])
                built[label, arm] = out / f"{arm}.pldn"
        finally:  # this run's daemon, by its runtime directory
            stop = subprocess.run([sys.executable, "-c", "from palladion.client import Client; Client().stop(wait=10)"],
                                  env=env, capture_output=True, text=True)
            if stop.returncode:
                failed = "\n".join(filter(None, [failed, f"{label}: stopping its palladiond failed (status "
                                                          f"{stop.returncode}):\n{(stop.stdout + stop.stderr)[-3000:]}"]))
        if failed:
            raise SystemExit(failed)
    return built, info


def keys(exe: str, pldn: Path, steps: int, frames: str, capture: bool = False):
    env = dict(os.environ, PALLADION_SELF_CHECK="0")
    t = time.perf_counter()
    run = subprocess.run([exe, "keys", str(pldn), "--steps", str(steps), "--frames", frames], check=True, env=env,
                         stdout=subprocess.PIPE if capture else subprocess.DEVNULL)
    return run.stdout if capture else time.perf_counter() - t


def checks(builds: dict, arms: tuple, built: dict, info: dict) -> list[dict]:
    """Per arm: whether the wires are the same apart from schema_version, whether the reveals
    are equally long, and, for trees whose packages are the same bytes, whether their snapshots
    are (at 1 and 8 steps); the attribution and after trees, when both are given, must build the
    same package bytes. Any of these failing stops the run, naming the arm and the trees."""
    rows, failures = [], []
    for arm in arms:
        labels = list(builds)
        wires = {info[k, arm]["versionless_sha256"] for k in labels}
        row = {"arm": arm, "wire_identical": len(wires) == 1,
               "schema_version": {k: info[k, arm]["schema_version"] for k in labels},
               "frames": {k: info[k, arm]["frames"] for k in labels}}
        for a in labels:
            for b in labels[labels.index(a) + 1:]:
                if info[a, arm]["package_sha256"] == info[b, arm]["package_sha256"]:
                    n = info[a, arm]["frames"]
                    row[f"same_snapshots_{a}_{b}"] = all(
                        keys(builds[a], built[a, arm], s, f"0:{n}", True) == keys(builds[b], built[b, arm], s, f"0:{n}", True)
                        for s in (1, 8))
        first = info[labels[0], arm]
        row.update({k: first[k] for k in ("trimmed_resources", "trimmed_curves", "changing", "dashed", "typeset_calls")})
        rows.append(row)
        print(json.dumps(row), flush=True)
        if not row["wire_identical"]:
            failures.append(f"{arm}: the wires differ apart from schema_version: "
                            + ", ".join(f"{k} {info[k, arm]['versionless_sha256'][:16]}" for k in labels))
        if len(set(row["frames"].values())) != 1:
            failures.append(f"{arm}: the reveals' lengths differ: {row['frames']}")
        if {"attribution", "after"} <= set(labels) and \
                info["attribution", arm]["package_sha256"] != info["after", arm]["package_sha256"]:
            failures.append(f"{arm}: attribution and after built different packages")
        failures += [f"{arm}: {k[len('same_snapshots_'):].replace('_', ' and ', 1)} differ in their snapshots"
                     for k, v in row.items() if k.startswith("same_snapshots_") and not v]
    if failures:
        raise SystemExit("measure.py: the trees do not run the same workload:\n" + "\n".join(failures))
    return rows


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", action="append", required=True, help="label=path, repeatable")
    ap.add_argument("--arm", action="append", choices=ARMS, help="repeatable (default: all)")
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--prep-runs", type=int, default=15)
    ap.add_argument("--check", action="store_true", help="build every arm in every tree once, untimed")
    ap.add_argument("--timed", action="store_true", help="the inner entry, which tools/measure runs; not for direct use")
    a = ap.parse_args()
    if not a.check and not a.timed:  # the outer invocation: the timed part under the measurement lock
        measure = str(ROOT / "tools" / "measure")
        os.execv(measure, [measure, sys.executable, *sys.argv, "--timed"])
    if a.timed and not a.check and not os.environ.get("PALLADION_MEASURE_LOCK_FILE"):
        # tools/measure names its lock to the command it runs; without it this is not under the lock.
        raise SystemExit("measure.py: --timed is the entry tools/measure runs; run without it to take the lock")
    # Absolute: the scene's subprocess runs in the scratch directory.
    builds = {k: str(Path(v).resolve()) for k, v in (x.split("=", 1) for x in a.pld_ir)}
    arms = tuple(a.arm or ARMS)
    # Under /tmp, short: the daemons' sockets live in it (macOS allows 103 bytes for their path).
    with tempfile.TemporaryDirectory(prefix="pr", dir="/tmp") as d:
        tmp = Path(d)
        built, info = packages(builds, arms, tmp)
        checks(builds, arms, built, info)
        if a.check:
            return 0
        load_before = os.getloadavg()
        for arm in arms:
            for steps in (1, 8):
                frames = info[next(iter(builds)), arm]["frames"] - 1  # equal in every tree (checks)
                one, many = ({k: [] for k in builds} for _ in range(2))
                for _ in range(a.runs):
                    for label, exe in builds.items():
                        one[label].append(keys(exe, built[label, arm], steps, "0:1"))
                        many[label].append(keys(exe, built[label, arm], steps, f"0:{1 + frames}"))
                for label in builds:
                    row = {"arm": arm, "steps": steps, "build": label, "frames": frames, "runs": a.runs,
                           "per_frame_ms": round((statistics.median(many[label]) - statistics.median(one[label]))
                                                 / frames * 1000, 4),
                           "per_run_ms": [round((m - o) / frames * 1000, 4) for o, m in zip(one[label], many[label])],
                           "one_s": [round(x, 6) for x in one[label]], "many_s": [round(x, 6) for x in many[label]],
                           "loadavg": os.getloadavg()[0]}
                    print(json.dumps(row), flush=True)
            prep = {k: [] for k in builds}
            for _ in range(a.prep_runs):
                for label, exe in builds.items():
                    prep[label].append(keys(exe, built[label, arm], 1, "0:0"))
            for label in builds:
                q = statistics.quantiles(prep[label], n=4)
                print(json.dumps({"arm": arm, "build": label, "prepare_ms": round(statistics.median(prep[label]) * 1000, 3),
                                  "prepare_iqr_ms": [round(q[0] * 1000, 3), round(q[2] * 1000, 3)],
                                  "runs": a.prep_runs, "loadavg": os.getloadavg()[0]}), flush=True)
        load_after = os.getloadavg()
    print(json.dumps({"loadavg_before": load_before, "loadavg_after": load_after, "cpus": os.cpu_count(),
                      "lock": os.environ.get("PALLADION_MEASURE_LOCK_FILE")}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
