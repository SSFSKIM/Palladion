"""Golden: Manim CE 0.20.1's `Homotopy`, frame by frame (C3 V5's warp pilot; the runner
and the golden's fields are `_v5.py`'s, the functions `_v5_homotopies.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_movement_warp.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_homotopies import namespace  # noqa: E402
from _v5_subjects import rate  # noqa: E402

SQUARE = [["new", "s", "Square", {"side_length": 1.5}], ["do", "s", "shift", [[0.5, 0.25, 0.0]]]]
CIRCLE = [["new", "s", "Circle", {"radius": 1.0}], ["do", "s", "shift", [[-0.5, 0.5, 0.0]]]]
# Members on different objects, one with curves.
GROUP = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-1.5, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.0, -0.5, 0.0]]],
         ["new", "s", "VGroup", "$a", "$b"]]
# `apply_function_kwargs` reaches `VMobject.apply_function`, which calls Mobject's without
# them (vectorized_mobject.py:1199): about_point and about_edge change nothing on a path.

# Moved and turned before the play: the test moves and turns it on the timeline instead.
MOVED = [["new", "s", "Square", {"side_length": 1.5}], ["do", "s", "shift", [[0.5, 0.25, 0.0]]],
         ["do", "s", "rotate", [0.6]]]


def case(name, frames, steps, fn, kwargs=None):
    return dict(name=name, frames=frames, play="f", watch=["s"], add=["s"], extra=namespace(),
                steps=steps + [["new", "h", f"homotopy_{fn}"], ["new", "f", "Homotopy", "$h", "$s", kwargs or {}]])


LIN = rate("linear")
CASES = [
    case("a shear of a square by the defaults: three seconds, smooth", 90, SQUARE, "shear"),
    case("a bend of a square: straight segments bend", 30, SQUARE + LIN, "bend", {"run_time": 1, "rate_func": "$linear"}),
    case("a bend of a circle", 30, CIRCLE, "bend", {"run_time": 1}),
    case("a swirl of a circle", 30, CIRCLE, "swirl", {"run_time": 1}),
    case("a swirl of a group", 30, GROUP, "swirl", {"run_time": 1}),
    case("a group under a lag", 30, GROUP, "bend", {"run_time": 1, "lag_ratio": 0.5}),
    case("a shear about a point: a VMobject's apply_function drops it", 30, SQUARE, "shear",
         {"run_time": 1, "apply_function_kwargs": {"about_point": [1.0, 0.5, 0.0]}}),
    case("a bend of a group about an edge: dropped too", 30, GROUP, "bend",
         {"run_time": 1, "apply_function_kwargs": {"about_edge": [-1.0, 1.0, 0.0]}}),
    case("a bend of a square moved and turned before it", 30, MOVED, "bend", {"run_time": 1}),
    # Two homotopies as members of a lagged group: each warps on its member's own clock.
    dict(name="two homotopies in one AnimationGroup under a lag", frames=45, play="f", watch=["a", "b"],
         add=["a", "b"], extra=namespace(),
         steps=GROUP + [["new", "h1", "homotopy_bend"], ["new", "h2", "homotopy_swirl"],
                        ["new", "ha", "Homotopy", "$h1", "$a", {"run_time": 1}],
                        ["new", "hb", "Homotopy", "$h2", "$b", {"run_time": 1}],
                        ["new", "f", "AnimationGroup", "$ha", "$hb", {"lag_ratio": 0.5}]]),
]

if __name__ == "__main__":
    generate("v5_movement_warp", CASES, __file__)
