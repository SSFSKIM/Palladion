"""Times scene evaluation on bench_builder.py's synthetic W-math-sized scene (2,337
paths in 47 groups, an expression on every tenth opacity, a tween per group): the
evaluator's creation, then each frame's evaluation, snapshot and frame key, from
`pld-ir keys` over a short and a long range (their difference is per frame).

    python3 cpp/eval/tests/py/bench_eval.py --pld-ir build/release/cpp/ir/pld-ir [--frames 240] [--runs 5]
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import statistics
import subprocess
import tempfile
import time
from pathlib import Path


def builder_scene():
    path = Path(__file__).resolve().parents[3] / "ir" / "tests" / "py" / "bench_builder.py"
    spec = importlib.util.spec_from_file_location("bench_builder", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.scene()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--frames", type=int, default=240)
    ap.add_argument("--steps", type=int, default=1)
    ap.add_argument("--runs", type=int, default=5)
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as d:
        wire, pldn = os.path.join(d, "s.wire"), os.path.join(d, "s.pldn")
        builder_scene().write_wire(wire)
        subprocess.run([a.pld_ir, "build", wire, "-o", pldn], check=True, capture_output=True)

        def timed(frames: int) -> float:
            t = time.perf_counter()
            subprocess.run([a.pld_ir, "keys", pldn, "--steps", str(a.steps), "--frames", f"0:{frames}"],
                           check=True, capture_output=True)
            return time.perf_counter() - t

        one = [timed(1) for _ in range(a.runs)]
        many = [timed(1 + a.frames) for _ in range(a.runs)]
    one_ms, many_ms = statistics.median(one) * 1000, statistics.median(many) * 1000
    print(json.dumps({"paths": 2337, "steps": a.steps, "runs": a.runs,
                      "process_with_one_frame_ms": round(one_ms, 1),
                      "per_frame_ms": round((many_ms - one_ms) / a.frames, 3), "loadavg": os.getloadavg()}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
