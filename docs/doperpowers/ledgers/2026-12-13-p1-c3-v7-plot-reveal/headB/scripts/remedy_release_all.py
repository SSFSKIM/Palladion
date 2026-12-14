"""Head B. The three remedy cases of `_check_warps` run in the pinned release (Manim CE 0.20.1, a dry run:
animations interpolated frame by frame at 30 fps, nothing rendered): the plot's points at each
frame, compared with the engine's points of the remedy path (the JSON argv[1]: case -> frame ->
points or null where the engine draws nothing; remedy_engine_all.py at b1e22bf32). Prints one line per frame and a
summary per case: out/remedy_release_all.out.
    ~/.local/share/palladion-spikes/s2/venv/bin/python -I remedy_release_all.py remedy_engine_all.json"""
import json
import sys

import numpy as np
from manim import AnimationGroup, ApplyMatrix, Axes, Create, Uncreate, linear

SHEAR = [[1.0, 0.5], [0.0, 1.0]]
engine = json.load(open(sys.argv[1]))


def strip(p):
    p = np.asarray(p, dtype=float)
    while len(p) > 4 and np.ptp(p[-4:], axis=0).max() < 1e-12:
        p = p[:-4]
    return p


def plot():
    g = Axes().plot(lambda x: x * x, x_range=[-2, 2])
    assert len(g.points) // 4 == 40
    return g


def run(steps):
    """steps: (animation maker, frames); the plot's points at each frame, the release's way
    (begin, interpolate at f / 30 of each frame, finish before the next)."""
    g, out, base = plot(), {}, 0
    for make, n in steps:
        a = make(g)
        a.begin()
        for f in range(n + 1):
            a.interpolate(f / n)
            out[base + f] = g.points.copy()
        a.finish()
        base += n
    return out


release = {
    "after": run([(lambda g: ApplyMatrix(SHEAR, g, run_time=1), 30),
                  (lambda g: Uncreate(g, rate_func=linear, run_time=1), 30)]),
    "beside": run([(lambda g: AnimationGroup(ApplyMatrix(SHEAR, g, run_time=1), Create(g, run_time=1)), 30)]),
    "on a part": run([(lambda g: Create(g, rate_func=lambda t: 0.5 * t, run_time=1), 30),
                      (lambda g: ApplyMatrix(SHEAR, g, run_time=1), 30)]),
}
for case, frames in release.items():
    worst, bad = 0.0, []
    for f, r in frames.items():
        e = engine[case].get(str(f))
        if e is None:
            print(f"{case:9s} {f:2d}: the engine draws nothing (the release's remover takes it off)")
            continue
        e, r = strip(e), strip(r)
        if e.shape != r.shape:
            print(f"{case:9s} {f:2d}: engine {len(e) // 4} curves, release {len(r) // 4} curves")
            bad.append(f)
            continue
        d = float(np.abs(e - r).max())
        worst = max(worst, d)
        print(f"{case:9s} {f:2d}: {len(e) // 4:2d} curves, max |engine - release| {d:.3g}")
        if d > 1e-9:
            bad.append(f)
    print(f"== {case}: {len(frames)} frames, max {worst:.3g}, frames beyond 1e-9: {bad}")
