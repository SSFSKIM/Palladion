"""M2's cost rows (C3 V7): a plot's sampling and clip, timed through `pld-ir`, before and
after, on core-SDK nodes only (a core ParametricCurve), so the same script times any tree
whose SDK and `pld-ir` it is given: the trunk the slot contains as "before", the slot's
head as "after". Not a test (pytest does not collect it); it prints one row a line.

    PYTHONPATH=<tree>/python python3 bench_plot.py --pld-ir <tree>/build/release/cpp/ir/pld-ir [--runs 5]

What is timed. A static curve is sampled once, at the first frame, so a time through
`pld-ir keys` holds the process start. To leave it out, a row's curve reads the scene's
time (1e-300 times it, which moves no sample), so it is sampled again at every frame,
and a row's cost per frame is the difference between `keys` over 1 + F frames and over 1
frame, over F: sampling, the clip ("after" only), the snapshot and its key. Each of the
two is the best of `--runs`. The refusal row cannot leave the process out (a refused
curve has no second frame): it is the refused snapshot's time less a trivial scene's.
"""

from __future__ import annotations

import argparse
import math
import os
import subprocess
import tempfile
import time

import numpy as np

from palladion import expr as X
from palladion.core import Group, ParametricCurve, Scene

FRAMES = 20


def curve(fn, t_range, zoom: float = 1.0, varies: bool = True) -> Group:
    """A stroked curve under a group scaled by `zoom`; reading time (by a term that moves
    no sample) where `varies`, so each frame samples it anew."""
    drift = X.time() * 1e-300 if varies else 0.0

    def traced(t):
        x, y = fn(t)
        return x, y + drift

    c = ParametricCurve(traced, t_range)
    c.stroke_width = 0.04
    c.stroke_opacity = 1.0
    g = Group(c)
    g.scale = (zoom, zoom, 1.0)
    return g


def build(scene: Scene, d: str, name: str) -> str:
    wire, pldn = os.path.join(d, name + ".wire"), os.path.join(d, name + ".pldn")
    scene.write_wire(wire)
    subprocess.run([PLD_IR, "build", wire, "-o", pldn], check=True, capture_output=True)
    return pldn


def best(cmd: list[str], runs: int, ok: bool = True) -> float:
    times = []
    for _ in range(runs):
        t = time.perf_counter()
        p = subprocess.run(cmd, capture_output=True)
        times.append(time.perf_counter() - t)
        if ok and p.returncode != 0:
            raise RuntimeError(f"{cmd}: {p.stderr.decode()[:400]}")
    return min(times) * 1000


def per_frame(pldn: str, runs: int) -> float:
    one = best([PLD_IR, "keys", pldn, "--frames", "0:1"], runs)
    many = best([PLD_IR, "keys", pldn, "--frames", f"0:{1 + FRAMES}"], runs)
    return (many - one) / FRAMES


def row(name: str, ms: float, note: str = "") -> None:
    utc = time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())
    print(f"{utc}  load {os.getloadavg()[0]:5.2f}  {name:<44} {ms:9.3f} ms  {note}", flush=True)


def main() -> int:
    global PLD_IR
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--runs", type=int, default=5)
    a = ap.parse_args()
    PLD_IR = a.pld_ir
    poles = {
        "tan [-3, 3]": (lambda t: (t, np.tan(t)), (-3.0, 3.0)),
        "1/x [-3, 3]": (lambda t: (t, 1.0 / t), (-3.0, 3.0)),
        "x tan x [-7, 7]": (lambda t: (t, t * np.tan(t)), (-7.0, 7.0)),
    }
    with tempfile.TemporaryDirectory() as d:
        # The pole table: a sampling (and its clip) per frame, at three zooms.
        for name, (fn, rng) in poles.items():
            for zoom in (1, 16, 1000):
                s = Scene(fps=60)
                s.add(curve(fn, rng, zoom))
                row(f"pole {name} zoom {zoom}, per frame", per_frame(build(s, d, "pole"), a.runs))
        # One re-sample of an ordinary plot.
        s = Scene(fps=60)
        s.add(curve(lambda t: (t, np.sin(t)), (-7.0, 7.0)))
        row("ordinary sin [-7, 7], a re-sample", per_frame(build(s, d, "sin"), a.runs))
        # The plot workload's frame time with the clip: K1's two functions and k sin x (k
        # a runtime input), static, so each frame is the clip, the snapshot and its key.
        s = Scene(fps=60)
        k = s.runtime_input("k", 0.5, min=0.0, max=1.0, label="k")
        s.add(curve(lambda t: (t, np.tan(t)), (-3.0, 3.0), varies=False),
              curve(lambda t: (t, t * np.sin(t)), (0.0, 100.0), varies=False),
              curve(lambda t: (t, k * np.sin(t)), (0.0, 2 * math.pi), varies=False))
        row("workload tan, t sin t, k sin x: frame time", per_frame(build(s, d, "workload"), a.runs))
        # The antiderivative's sampling, without the process: the integral of k u^2 from 0
        # to x as 50 trapezoids, its k reading time so each frame samples it anew.
        k = 1.0 + X.time() * 1e-300

        def integral(t):
            h = t / 50.0
            f = [k * (i * h) * (i * h) for i in range(51)]
            return t, h * (sum(f[1:50]) + 0.5 * (f[0] + f[50]))

        s = Scene(fps=60)
        s.add(curve(integral, (-3.0, 3.0), varies=False))
        row("antiderivative (50 trapezoids), per frame", per_frame(build(s, d, "integral"), a.runs))
        # The time to refuse a curve that fails in one narrow stretch (sin 1/x near 0), the
        # process included, less a trivial scene's (a refused curve has no second frame).
        s = Scene(fps=60)
        s.add(curve(lambda t: (t, np.sin(1.0 / t)), (-1.0, 1.0), varies=False))
        refused = build(s, d, "refused")
        p = subprocess.run([PLD_IR, "snapshot", refused, "--frame", "0"], capture_output=True, text=True)
        status = "refused" if p.returncode != 0 else "resolved"
        s = Scene(fps=60)
        s.add(curve(lambda t: (t, t), (0.0, 1.0), varies=False))
        trivial = build(s, d, "trivial")
        ms = best([PLD_IR, "snapshot", refused, "--frame", "0"], a.runs, ok=False) - \
            best([PLD_IR, "snapshot", trivial, "--frame", "0"], a.runs)
        row("refuse sin(1/x) [-1, 1], less a trivial scene", ms, status)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
