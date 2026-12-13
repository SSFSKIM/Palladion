"""Golden: where Manim CE 0.20.1's `Create` (linear) leaves the end of a plotted graph's
visible part, at proportions of the animation (C3 V7: a plot's reveal, by proportion of
Manim's curves counted across the pieces, `pointwise_become_partial`).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v7_reveal.py

Each case plots `function` (`sin` or `tan`) on Manim's default axes over `x_range`, with
`discontinuities` and `dt` where given, and records the input of the visible part's end
(`p2c` of the last point, its x) at each of `proportions`: a plain plot, one whose range
is not a whole number of steps (its last curve is short), and two with declared breaks
(each piece gets curves by its own length; the breaks take none).

The cases with an `animation` (`Uncreate`, linear; `ShowPassingFlash`, `time_width` 0.4,
linear) record both ends of the visible part, `start_x` and `end_x`, at their own
`proportions` (each a frame of a one-second animation at 60 fps: 1/60 a flash's leading edge
entering, 59/60 the last frame before its finish): the reveals whose ends both move, or move
from the end.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402
from manim import Axes, Create, ShowPassingFlash, Uncreate, linear  # noqa: E402

from _golden import f64, write  # noqa: E402

PROPORTIONS = [0.0, 0.1, 0.25, 0.5, 0.75, 0.9, 1.0]
HALF_PI = float(np.pi / 2)
CASES = [
    ("sin", "sin", [-3.0, 3.0], {}),
    ("sin, a short last curve", "sin", [-3.0, 2.995], {}),
    ("tan, breaks declared", "tan", [-3.0, 3.0], {"discontinuities": [-HALF_PI, HALF_PI]}),
    ("tan, breaks declared, dt 0.1", "tan", [-3.0, 3.0], {"discontinuities": [-HALF_PI, HALF_PI], "dt": 0.1}),
]


def main() -> None:
    cases = []
    for name, fn, x_range, kw in CASES:
        ax = Axes()
        g = ax.plot({"sin": np.sin, "tan": np.tan}[fn], x_range=x_range, **kw)
        anim = Create(g, rate_func=linear)
        anim.begin()
        ends = []
        for a in PROPORTIONS:
            anim.interpolate(a)
            ends.append(ax.p2c(g.points[-1])[0])
        anim.finish()
        cases.append({"name": name, "function": fn, "x_range": x_range, **kw, "proportions": f64(PROPORTIONS),
                      "end_x": f64(ends), "curves": g.get_num_curves()})
    for name, fn, x_range, kw in CASES[:2]:
        for label, make, proportions in (("Uncreate", lambda g: Uncreate(g, rate_func=linear), [0.25, 0.5, 0.75, 1.0]),
                                         ("ShowPassingFlash",
                                          lambda g: ShowPassingFlash(g, time_width=0.4, rate_func=linear),
                                          [0.0, 1 / 60, 0.5, 59 / 60])):
            ax = Axes()
            g = ax.plot({"sin": np.sin, "tan": np.tan}[fn], x_range=x_range, **kw)
            anim = make(g)
            anim.begin()
            starts, ends = [], []
            for a in proportions:
                anim.interpolate(a)
                starts.append(ax.p2c(g.points[0])[0])
                ends.append(ax.p2c(g.points[-1])[0])
            cases.append({"name": f"{name}, {label}", "animation": label, "function": fn, "x_range": x_range, **kw,
                          "proportions": f64(proportions), "start_x": f64(starts), "end_x": f64(ends)})
    print(write("v7_reveal", cases, __file__))


if __name__ == "__main__":
    main()
