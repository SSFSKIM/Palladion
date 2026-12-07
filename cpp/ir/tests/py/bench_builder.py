"""Times the Python builder on a synthetic W-math-sized scene (C1 K1 acceptance,
Empirical unknowns: whether the Python FlatBuffers emitter keeps the builder's share
of the edit loop small).

W-math (S1) is 2,337 paths and 172 k verbs. This scene is generated here, with the
same counts: 47 equation-like groups of glyph outlines (closed cubic loops), each
path with fill and stroke properties, an expression on some opacities, and a tween
per group. The arrays travel as resources (FD4). Nothing is read from W-math itself.

    python3 cpp/ir/tests/py/bench_builder.py [--pld-ir build/release/cpp/ir/pld-ir] [--runs 7]
"""

from __future__ import annotations

import argparse
import json
import os
import statistics
import subprocess
import tempfile
import time

import numpy as np

PATHS, VERBS = 2337, 172_000


def scene():
    from palladion import expr as E
    from palladion.core import Group, Path, Scene

    rng = np.random.default_rng(20261206)
    s = Scene(fps=60)
    per_path = VERBS // PATHS  # 73 verbs: MoveTo, 71 CubicTo, Close
    cubics = per_path - 2
    verbs = np.array([0] + [3] * cubics + [4], dtype=np.uint8)
    beats = [s.beat(1.0) for _ in range(47)]
    s.timeline = s.seq(*beats)
    groups = []
    for g in range(47):
        grp = Group(type_name="MathTex")
        grp.translation = (float(g % 8) - 4.0, 3.0 - float(g // 8), 0.0)
        n = PATHS // 47 + (1 if g < PATHS % 47 else 0)
        for i in range(n):
            angles = np.linspace(0.0, 2 * np.pi, 3 * cubics + 1)
            radius = 0.05 + 0.02 * rng.random(angles.size)
            pts = np.stack([np.cos(angles) * radius + 0.12 * i, np.sin(angles) * radius], axis=1)
            p = Path(verbs, pts, type_name="Glyph")
            p.fill_color = (1.0, 1.0, 1.0)
            p.fill_opacity = 1.0
            p.stroke_color = (1.0, 1.0, 1.0)
            p.stroke_width = 0.0
            if i % 10 == 0:
                p.opacity = 0.5 + 0.5 * E.sin(E.time() * 2.0 + float(i))
            grp.add(p)
        grp.animate("opacity", to=1.0, start=0.0, during=beats[g], rate=lambda a: a * a * (3 - 2 * a))
        groups.append(grp)
    s.add(*groups)
    return s


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", default="")
    ap.add_argument("--runs", type=int, default=7)
    a = ap.parse_args()
    construct, emit, build, size = [], [], [], 0
    for _ in range(a.runs):
        t0 = time.perf_counter()
        s = scene()
        t1 = time.perf_counter()
        wire = s.to_wire()
        t2 = time.perf_counter()
        construct.append(t1 - t0)
        emit.append(t2 - t1)
        size = len(wire)
        if a.pld_ir:
            with tempfile.TemporaryDirectory() as d:
                w, out = os.path.join(d, "s.wire"), os.path.join(d, "s.pldn")
                with open(w, "wb") as f:
                    f.write(wire)
                t3 = time.perf_counter()
                subprocess.run([a.pld_ir, "build", w, "-o", out], check=True, capture_output=True)
                build.append(time.perf_counter() - t3)
    ms = lambda xs: round(statistics.median(xs) * 1000, 1) if xs else None
    print(json.dumps({"paths": PATHS, "wire_bytes": size, "runs": a.runs, "construct_ms": ms(construct),
                      "emit_ms": ms(emit), "pld_ir_build_ms": ms(build), "loadavg": os.getloadavg()}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
