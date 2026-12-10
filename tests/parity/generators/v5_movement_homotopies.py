"""Golden: Manim CE 0.20.1's `ComplexHomotopy` and `SmoothedVectorizedHomotopy`, frame by
frame (C3 V5, M4; the runner and the golden's fields are `_v5.py`'s, the functions
`_v5_warps.py`'s and `_v5_homotopies.py`'s).

The pinned `SmoothedVectorizedHomotopy` raises `NameError` at its first frame: its module
imports `VMobject` for type checking only (`manim/animation/movement.py:118`). The
coverage table's row is `better`: the counterpart does what the class is written to do.
This generator gives the module the name it lacks, so the golden is the class as written
(the homotopy, then `make_smooth()` on each member at every frame).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_movement_homotopies.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
import manim.animation.movement as movement  # noqa: E402
from _v5 import generate  # noqa: E402
from _v5_homotopies import namespace as homotopies  # noqa: E402
from _v5_subjects import rate  # noqa: E402
from _v5_warps import namespace as warps  # noqa: E402

SQUARE = [["new", "s", "Square", {"side_length": 1.5}], ["do", "s", "shift", [[0.5, 0.25, 0.0]]]]
CIRCLE = [["new", "s", "Circle", {"radius": 1.0}], ["do", "s", "shift", [[-0.5, 0.5, 0.0]]]]
# Members on different objects, one with curves.
GROUP = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-1.5, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.0, -0.5, 0.0]]],
         ["new", "s", "VGroup", "$a", "$b"]]
# A square with a corner at the origin.
ORIGIN = [["new", "s", "Square", {"side_length": 1.0}], ["do", "s", "shift", [[0.5, 0.5, 0.0]]]]
# Two subpaths in one member: smoothing keeps them apart.
TWO = [["new", "s", "VMobject"], ["do", "s", "set_points_as_corners", [[[-1.5, 0.0, 0.0], [-0.5, 0.75, 0.0],
                                                                         [0.0, -0.25, 0.0], [-1.5, 0.0, 0.0]]]],
       ["do", "s", "start_new_path", [[0.5, 0.0, 0.0]]],
       ["do", "s", "add_line_to", [[1.5, 0.5, 0.0]]], ["do", "s", "add_line_to", [[1.0, -1.0, 0.0]]]]


def case(name, frames, steps, cls, fn, kwargs=None):
    return dict(name=name, frames=frames, play="f", watch=["s"], add=["s"], extra={**homotopies(), **warps()},
                steps=steps + [["new", "h", fn], ["new", "f", cls, "$h", "$s", kwargs or {}]])


LIN = rate("linear")
ONE = {"run_time": 1}
CASES = [
    case("ComplexHomotopy by the defaults: a spin of a square, three seconds, smooth", 90, SQUARE,
         "ComplexHomotopy", "fn_spin"),
    case("ComplexHomotopy: a power and a sum, a circle, linear", 30, CIRCLE + LIN, "ComplexHomotopy", "fn_blend",
         {"run_time": 1, "rate_func": "$linear"}),
    case("ComplexHomotopy: a quotient and an exponential, a group under a lag", 30, GROUP, "ComplexHomotopy",
         "fn_bulge", {"run_time": 1, "lag_ratio": 0.5}),
    case("ComplexHomotopy: the complex sine and a real power", 30, CIRCLE, "ComplexHomotopy", "fn_twist", ONE),
    case("SmoothedVectorizedHomotopy by the defaults: a shear of a square, its corners smoothed", 90, SQUARE,
         "SmoothedVectorizedHomotopy", "homotopy_shear"),
    case("SmoothedVectorizedHomotopy: a bend of a circle", 30, CIRCLE, "SmoothedVectorizedHomotopy",
         "homotopy_bend", ONE),
    case("SmoothedVectorizedHomotopy: a swirl of a group under a lag", 30, GROUP, "SmoothedVectorizedHomotopy",
         "homotopy_swirl", {"run_time": 1, "lag_ratio": 0.5}),
    case("SmoothedVectorizedHomotopy: two subpaths, one closed, smoothed apart", 30, TWO,
         "SmoothedVectorizedHomotopy", "homotopy_bend", ONE),
    # An anchor at the origin: a real power of 0, its exponent 0 at t = 0 (1) and positive after (0).
    case("ComplexHomotopy: z^t with an anchor at the origin", 30, ORIGIN, "ComplexHomotopy", "fn_power", ONE),
    case("ComplexHomotopy: z^(1+t) with an anchor at the origin", 30, ORIGIN, "ComplexHomotopy", "fn_rise", ONE),
    # Warps as members of a lagged group: each member's warp spans its own interval.
    dict(name="LaggedStart of two ComplexHomotopy", frames=45, play="f", watch=["s"], add=["s"],
         extra={**homotopies(), **warps()},
         steps=GROUP + [["new", "h", "fn_bulge"], ["new", "f1", "ComplexHomotopy", "$h", "$a", ONE],
                        ["new", "f2", "ComplexHomotopy", "$h", "$b", ONE],
                        ["new", "f", "LaggedStart", "$f1", "$f2", {"lag_ratio": 0.5}]]),
]

if __name__ == "__main__":
    try:  # the pinned class as released: its first frame
        pinned = movement.SmoothedVectorizedHomotopy(lambda x, y, z, t: (x, y, z), manim.Square())
        pinned.begin()
        sys.exit("the pinned SmoothedVectorizedHomotopy no longer raises: its row is not `better`")
    except NameError:
        pass
    movement.VMobject = manim.VMobject  # the name its module imports for type checking only
    generate("v5_movement_homotopies", CASES, __file__)
