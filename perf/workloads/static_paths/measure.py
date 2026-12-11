"""What a frame costs before it is drawn, by `pld-ir keys` (K1.f): the evaluation, the
snapshot, its check and the frame key, per frame, on two scenes at 1 and 8 shutter
steps, for one or more builds of pld-ir side by side.

Scenes: static_paths.py's 10^4 static paths (V1's stand-in for W-illus, nothing
moves), bench_builder.py's W-math-sized scene (2,337 paths, a tween per group), and
that scene with one Transform (w_math_morph: a glyph morphs into a square over the
first beat, frames 0 to 60 of the 120 timed). --scene picks some of them.
Per frame is (time of frames 0..1+F) - (time of frame 0 alone), over F, the median
of the runs; builds alternate within each run, so load drifts alike on all of them.
The script runs under the machine's measurement lock (tools/measure) and the load average is
recorded beside it. With --profile (Linux), each build is also sampled at 1 and 8
steps by perf/tools/profile's SIGPROF sampler and the time split by category: over
the whole process (split_pct), and over the frame loop alone (loop_pct, with
loop_ms its share of per_frame_ms): the samples under the per-frame calls only.

    The lock is taken inside: the invocation below runs its timed part (`--timed`, the inner
    entry) under tools/measure, which alone decides about the lock. From a checkout root, inside
    tools/env:
    python3 perf/workloads/static_paths/measure.py \\
        --pld-ir before=<old pld-ir> --pld-ir after=build/release/cpp/ir/pld-ir [--profile]
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PROFILE = ROOT / "perf/tools/profile"


def load(path: Path, name: str):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def w_math_morph(bench):
    """W-math with one Transform: the first group's first glyph morphs into a square over
    the first beat, its progress tweened 0 to 1; the square, its target, below the groups."""
    import numpy as np
    from palladion.core import Morph, Path as Shape

    s = bench.scene()
    beat = s.timeline.children[0]
    source = s.root.children[0].children[0]
    target = Shape(np.array([0, 1, 1, 1, 4], dtype=np.uint8),
                   np.array([[-0.3, -0.3], [0.3, -0.3], [0.3, 0.3], [-0.3, 0.3]]), type_name="Square")
    target.translation = (0.0, -3.0, 0.0)
    target.fill_color, target.fill_opacity = (0.2, 0.6, 1.0), 1.0
    target.stroke_color, target.stroke_width = (1.0, 1.0, 1.0), 0.04
    morph = Morph(source, target, during=beat, type_name="Transform")
    morph.tween("morph_progress", start=0.0, to=1.0, during=beat)
    s.add(target, morph)
    return s


SCENES = ("static_paths_1e4", "w_math", "w_math_morph")


def scenes(out: Path, pld_ir: str, names=SCENES) -> dict[str, Path]:
    env = dict(os.environ, PYTHONPATH=str(ROOT / "python"))
    if "static_paths_1e4" in names:
        subprocess.run([sys.executable, str(Path(__file__).with_name("static_paths.py")), str(out), "10000"],
                       check=True, env=env)
    bench = load(ROOT / "cpp/ir/tests/py/bench_builder.py", "bench_builder")
    if "w_math" in names:
        bench.scene().write_wire(out / "w_math.wire")
    if "w_math_morph" in names:
        w_math_morph(bench).write_wire(out / "w_math_morph.wire")
    built = {}
    for name in names:
        wire = out / ("static_paths.wire" if name == "static_paths_1e4" else f"{name}.wire")
        built[name] = out / f"{name}.pldn"
        subprocess.run([pld_ir, "build", str(wire), "-o", str(built[name])], check=True, capture_output=True)
    return built


def keys(pld_ir: str, pldn: Path, steps: int, frames: int, env=None) -> float:
    t = time.perf_counter()
    subprocess.run([pld_ir, "keys", str(pldn), "--steps", str(steps), "--frames", f"0:{frames}"],
                   check=True, stdout=subprocess.DEVNULL, env=env)
    return time.perf_counter() - t


def profile(pld_ir: str, pldn: Path, steps: int, frames: int, tmp: Path) -> dict:
    sampler = tmp / "sampler.so"
    if not sampler.exists():
        subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-o", str(sampler), str(PROFILE / "sampler.c")], check=True)
    prefix = tmp / f"s{os.getpid()}_{time.monotonic_ns()}"
    keys(pld_ir, pldn, steps, frames, env=dict(os.environ, SAMPLER_OUT=str(prefix), LD_PRELOAD=str(sampler)))
    report = subprocess.run([sys.executable, str(PROFILE / "report.py"), str(prefix), pld_ir, "12"],
                            check=True, capture_output=True, text=True).stdout
    split, loop, top, section = {}, {}, [], None
    for line in report.splitlines():
        if line.startswith("inclusive"):
            section = split
        elif line.startswith("frame loop"):
            section = loop
        elif line.startswith("self"):
            section = top
        elif section is top and "%" in line:
            top.append(line.strip())
        elif section is not None and "%" in line:
            pct, name = line.strip().split("%", 1)
            section[name.strip()] = float(pct)
    # split_pct: the whole process; loop_pct: the frame loop alone (samples under the
    # per-frame calls, report.py's in_frame_loop), the shares of per_frame_ms.
    return {"split_pct": split, "loop_pct": loop, "top_self": top}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", action="append", required=True, help="label=path, repeatable")
    ap.add_argument("--frames", type=int, default=0, help="F (default: 40 at 8 steps on 10^4 paths, else 120)")
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--scene", action="append", choices=SCENES, help="repeatable (default: all)")
    ap.add_argument("--profile", action="store_true")
    ap.add_argument("--timed", action="store_true", help="the inner entry, which tools/measure runs; not for direct use")
    a = ap.parse_args()
    if not a.timed:  # the outer invocation: the timed part under the machine's measurement lock
        measure = str(Path(__file__).resolve().parents[3] / "tools" / "measure")
        os.execv(measure, [measure, sys.executable, *sys.argv, "--timed"])
    builds = dict(x.split("=", 1) for x in a.pld_ir)
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        built = scenes(tmp, next(iter(builds.values())), tuple(a.scene or SCENES))
        load_before = os.getloadavg()
        rows = []
        for scene, pldn in built.items():
            for steps in (1, 8):
                frames = a.frames or (40 if steps == 8 and scene.startswith("static") else 120)
                one = {k: [] for k in builds}
                many = {k: [] for k in builds}
                for _ in range(a.runs):
                    for label, exe in builds.items():
                        one[label].append(keys(exe, pldn, steps, 1))
                        many[label].append(keys(exe, pldn, steps, 1 + frames))
                for label, exe in builds.items():
                    row = {"scene": scene, "steps": steps, "build": label, "frames": frames, "runs": a.runs,
                           "per_frame_ms": round((statistics.median(many[label]) - statistics.median(one[label]))
                                                 / frames * 1000, 2),
                           # each run's own figure and the raw seconds, so the medians and the
                           # run-to-run spread can be recomputed from the row alone
                           "per_run_ms": [round((m - o) / frames * 1000, 3) for o, m in zip(one[label], many[label])],
                           "one_s": [round(x, 6) for x in one[label]], "many_s": [round(x, 6) for x in many[label]]}
                    if a.profile:
                        row.update(profile(exe, pldn, steps, frames, tmp))
                        row["loop_ms"] = {k: round(v * row["per_frame_ms"] / 100, 2) for k, v in row["loop_pct"].items()}
                    rows.append(row)
                    print(json.dumps(row), flush=True)
        load_after = os.getloadavg()
    print(json.dumps({"loadavg_before": load_before, "loadavg_after": load_after, "cpus": os.cpu_count(),
                      "lock": os.environ.get("PALLADION_MEASURE_LOCK_FILE")}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
