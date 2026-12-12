"""C1's property 3 (b): what the step stage costs, by `pld-ir build`, per frame per plan step
and as a share of the build, over the arms of the README. Each arm is built with its step
clips and without them (the same scene); the stage's time is the difference. The median of
`--runs` runs; with and without alternate within a run, so load drifts alike on both.

The timed part runs under the machine's measurement lock (tools/measure), with the load average
recorded beside it. `--check` builds each arm once, untimed and without the lock: the workload
is runnable. From a checkout root, inside tools/env, with a release build:

    python3 perf/workloads/step_clip/measure.py --pld-ir build/release/cpp/ir/pld-ir [--check]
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
# (clips, frames, plan, unrelated): the grid, and the arm of 10^4 unrelated nodes.
ARMS = [(c, f, p, 0) for c in (1, 16) for f in (300, 3000) for p in (1, 32)] + [(1, 300, 1, 10000)]


def wire(out: Path, arm: tuple, steps: bool) -> Path:
    clips, frames, plan, unrelated = arm
    name = f"c{clips}_f{frames}_p{plan}_u{unrelated}" + ("" if steps else "_none")
    env = dict(os.environ, PYTHONPATH=str(ROOT / "python"))
    subprocess.run([sys.executable, str(Path(__file__).with_name("step_clip.py")), str(out), name, "--clips",
                    str(clips), "--frames", str(frames), "--plan", str(plan), "--unrelated", str(unrelated)] +
                   ([] if steps else ["--no-steps"]), check=True, env=env)
    return out / f"{name}.wire"


def build(pld_ir: str, w: Path) -> float:
    t = time.perf_counter()
    subprocess.run([pld_ir, "build", str(w), "-o", str(w.with_suffix(".pldn"))], check=True, capture_output=True)
    return time.perf_counter() - t


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--check", action="store_true", help="build each arm once, untimed")
    ap.add_argument("--timed", action="store_true", help="the inner entry, which tools/measure runs; not for direct use")
    a = ap.parse_args()
    if not a.check and not a.timed:  # the outer invocation: the timed part under the measurement lock
        measure = str(ROOT / "tools" / "measure")
        os.execv(measure, [measure, sys.executable, *sys.argv, "--timed"])
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        wires = {arm: (wire(out, arm, True), wire(out, arm, False)) for arm in ARMS}
        if a.check:
            for arm, (with_steps, without) in wires.items():
                build(a.pld_ir, with_steps)
                build(a.pld_ir, without)
                print(json.dumps({"arm": arm, "built": True}))
            return 0
        load_before = os.getloadavg()
        times = {arm: ([], []) for arm in ARMS}
        for _ in range(a.runs):
            for arm, (with_steps, without) in wires.items():
                times[arm][0].append(build(a.pld_ir, with_steps))
                times[arm][1].append(build(a.pld_ir, without))
        load_after = os.getloadavg()
        rows = []
        for (clips, frames, plan, unrelated), (w, wo) in times.items():
            whole, rest = statistics.median(w), statistics.median(wo)
            stage = whole - rest
            rows.append({"clips": clips, "frames": frames, "plan": plan, "unrelated": unrelated,
                         "build_s": whole, "stage_s": stage, "stage_share": stage / whole if whole else 0.0,
                         "us_per_frame_per_plan_step": 1e6 * stage / (clips * frames * plan),
                         "us_per_frame": 1e6 * stage / frames})
        print(json.dumps({"loadavg_before": load_before, "loadavg_after": load_after, "cpus": os.cpu_count(),
                          "rows": rows}, indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
