"""Golden `v7_remedy`: the pinned release's run of two scenes the SDK refuses for a traced plot
across a warp (`animation/creation.py` `_check_warps`), whose remedy (a path of the plot's points,
`_PLOT_WARP_REMEDY`) the engine draws. The release runs the scene as the author wrote it, on the
plot itself; the plot's control points are recorded at every frame of a 30 fps dry run (each
animation begun, interpolated at each of its frames, finished before the next; nothing rendered).

The plot is `Axes().plot(lambda x: x * x, x_range=[-2, 2])` (40 curves); SHEAR is [[1, 0.5], [0, 1]]
about the origin, ApplyMatrix's default.

- `after`: ApplyMatrix(SHEAR, run_time=1), then Uncreate(rate_func=linear, run_time=1).
- `on a part`: Create(rate_func=lambda t: 0.5 * t, run_time=1), then ApplyMatrix(SHEAR, run_time=1).

Each case's `frames` is one array of points per frame, 0 to 60, n x 2 (every z is 0). The case of a
warp beside the reveal is not here: the release shows only the animation listed last (C3 AD18's
named difference).
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402
from manim import ApplyMatrix, Axes, Create, Uncreate, linear  # noqa: E402

from _golden import f64, write  # noqa: E402

SHEAR = [[1.0, 0.5], [0.0, 1.0]]
FPS = 30


def run(steps) -> list:
    g = Axes().plot(lambda x: x * x, x_range=[-2, 2])
    assert len(g.points) // 4 == 40
    frames = []
    for k, make in enumerate(steps):
        a = make(g)
        a.begin()
        for f in range(0 if k == 0 else 1, FPS + 1):  # a step's first frame is the last one's end
            a.interpolate(f / FPS)
            frames.append(f64(np.array(g.points)[:, :2]))
        a.finish()
    return frames


def main() -> None:
    cases = [
        {"name": "after", "fps": FPS, "frames": run([lambda g: ApplyMatrix(SHEAR, g, run_time=1),
                                                     lambda g: Uncreate(g, rate_func=linear, run_time=1)])},
        {"name": "on a part", "fps": FPS, "frames": run([lambda g: Create(g, rate_func=lambda t: 0.5 * t, run_time=1),
                                                         lambda g: ApplyMatrix(SHEAR, g, run_time=1)])},
    ]
    print(write("v7_remedy", cases, __file__))


if __name__ == "__main__":
    main()
