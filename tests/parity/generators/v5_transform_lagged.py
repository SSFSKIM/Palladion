"""Golden: Manim CE 0.20.1's `ReplacementTransform`s as members of a lagged group, frame
by frame (C3 V5 M3; the runner and the golden's fields are `_v5.py`'s): `LaggedStart`
begins every member at its start, each morph runs on its own window of the group's
clock, and each target replaces its source at the group's clean-up.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_lagged.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5 import generate  # noqa: E402

A = [["new", "a", "Square", {"side_length": 1.5}], ["do", "a", "shift", [[-1.5, 0.0, 0.0]]]]
B = [["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[0.0, 0.5, 0.0]]]]
C = [["new", "c", "Triangle"], ["do", "c", "shift", [[1.5, -0.5, 0.0]]]]
D = [["new", "d", "Circle", {"radius": 0.4, "fill_opacity": 1.0}], ["do", "d", "shift", [[1.5, 1.5, 0.0]]]]


def mover(a):
    """A move of the source, the first member of the group: Manim's morph, begun with the
    group, copies the source before it moves."""
    return a.animate(run_time=0.5).shift(manim.RIGHT)


def rt(name, src, dst, kwargs):
    return ["new", name, "ReplacementTransform", f"${src}", f"${dst}", kwargs]


CASES = [
    dict(name="two morphs in a LaggedStart overlapping, its run time given", frames=30, play="f",
         watch=["a", "b", "c", "d"], add=["a", "c"],
         steps=A + B + C + D + [rt("r1", "a", "b", {"run_time": 0.5}), rt("r2", "c", "d", {"run_time": 0.5}),
                                ["new", "f", "LaggedStart", "$r1", "$r2", {"lag_ratio": 0.5, "run_time": 1.0}]]),
    dict(name="two morphs in a LaggedStart, one along an arc, the other lagging its own", frames=30, play="f",
         watch=["a", "b", "c", "d"], add=["a", "c"],
         steps=A + B + C + D + [["new", "linear", "rate_linear"],
                                rt("r1", "a", "b", {"run_time": 0.5, "path_arc": 1.5}),
                                rt("r2", "c", "d", {"run_time": 0.5, "rate_func": "$linear"}),
                                ["new", "f", "LaggedStart", "$r1", "$r2", {"lag_ratio": 1.0}]]),
    # A witness of the group's clock: the source moves before its morph begins, and the
    # morph starts from where it stood at the group's start, as Manim's does.
    dict(name="a source moved by an earlier member of the group before its morph begins", frames=30, play="f",
         watch=["a", "b"], add=["a"], extra={"mover": mover},
         steps=A + B + [["new", "m", "mover", "$a"], rt("r1", "a", "b", {"run_time": 0.5}),
                        ["new", "f", "LaggedStart", "$m", "$r1", {"lag_ratio": 1.0}]]),
]

if __name__ == "__main__":
    generate("v5_transform_lagged", CASES, __file__)
