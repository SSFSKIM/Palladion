"""Golden: Manim CE 0.20.1's pointwise transforms, frame by frame (C3 V5, M4): 
`ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyMatrix` and
`ApplyPointwiseFunctionToCenter` (the runner and the golden's fields are `_v5.py`'s, the
functions `_v5_warps.py`'s).

Each is a `Transform` to a target Manim makes once, at `begin`, by applying the function
to a copy of the subject (`VMobject.apply_function`: handles carried with their anchors),
then interpolated point by point along `path_func`.

- `ApplyComplexFunction` as executed moves points straight unless `path_arc` is given:
  its `_init_path_func` (`manim/animation/transform.py:694`), which would take the arc
  from the function's value at 1, is never called in this release (`Transform` sets its
  path from `path_arc` in a property setter, `:171`), so the default arc is `Transform`'s
  0. The case of `quarter` (whose value at 1 is 1.1i) records it.
- The pinned `ApplyPointwiseFunctionToCenter` cannot be constructed: its `__init__`
  passes `ApplyPointwiseFunction` one argument where it takes two
  (`manim/animation/transform.py:536`, a `TypeError` whatever is given). Its cases here
  are the class as written: an `ApplyMethod` of `mobject.move_to` whose point is the
  function of the subject's centre when the animation begins (its `begin`, `:538`), at
  `ApplyPointwiseFunction`'s default run time, 3 s.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_pointwise.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
import numpy as np  # noqa: E402
from _v5 import generate  # noqa: E402
from _v5_subjects import rate  # noqa: E402
from _v5_warps import namespace as warps  # noqa: E402


class ApplyPointwiseFunctionToCenter(manim.ApplyPointwiseFunctionToCenter):
    """The pinned class as written (the module's docstring): its `begin` is the pinned one."""

    def __init__(self, function, mobject, run_time=manim.DEFAULT_POINTWISE_FUNCTION_RUN_TIME, **kwargs):
        self.function = function
        manim.ApplyMethod.__init__(self, mobject.move_to, run_time=run_time, **kwargs)


SQUARE = [["new", "s", "Square", {"side_length": 1.5, "fill_opacity": 0.5}], ["do", "s", "shift", [[0.5, 0.25, 0.0]]]]
CIRCLE = [["new", "s", "Circle", {"radius": 1.0}], ["do", "s", "shift", [[-0.5, 0.5, 0.0]]]]
GROUP = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-1.5, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.0, -0.5, 0.0]]],
         ["new", "s", "VGroup", "$a", "$b"]]
# A turned triangle beside the origin: a matrix about a point.
TRIANGLE = [["new", "s", "Triangle"], ["do", "s", "rotate", [0.4]], ["do", "s", "shift", [[1.0, -0.5, 0.0]]]]


def case(name, frames, steps, cls, fn, kwargs=None):
    head = [["new", "h", fn]] if fn.startswith("fn_") else []
    first = "$h" if head else {"array": fn} if isinstance(fn, list) else fn
    return dict(name=name, frames=frames, play="f", watch=["s"], add=["s"],
                extra={**warps(), "ApplyPointwiseFunctionToCenter": ApplyPointwiseFunctionToCenter},
                steps=steps + head + [["new", "f", cls, first, "$s", kwargs or {}]])


def matrix_case(name, frames, steps, matrix, kwargs=None):
    return dict(name=name, frames=frames, play="f", watch=["s"], add=["s"], extra=warps(),
                steps=steps + [["new", "f", "ApplyMatrix", {"array": matrix}, "$s", kwargs or {}]])


LIN = rate("linear")
ONE = {"run_time": 1}
APF, ACF, APC = "ApplyPointwiseFunction", "ApplyComplexFunction", "ApplyPointwiseFunctionToCenter"
CASES = [
    case("ApplyPointwiseFunction by the defaults: a bend of a square, three seconds", 90, SQUARE, APF, "fn_bend"),
    case("ApplyPointwiseFunction: a swirl of a circle, linear", 30, CIRCLE + LIN, APF, "fn_swirl",
         {"run_time": 1, "rate_func": "$linear"}),
    case("ApplyPointwiseFunction: a group under a lag", 30, GROUP, APF, "fn_bend", {"run_time": 1, "lag_ratio": 0.5}),
    case("ApplyPointwiseFunction along an arc", 30, SQUARE, APF, "fn_bend", {"run_time": 1, "path_arc": 1.2}),
    case("ApplyPointwiseFunction along an arc of pi", 30, CIRCLE, APF, "fn_swirl",
         {"run_time": 1, "path_arc": float(np.pi)}),
    case("ApplyPointwiseFunction along an arc about IN", 30, GROUP, APF, "fn_bend",
         {"run_time": 1, "path_arc": 0.8, "path_arc_axis": [0.0, 0.0, -1.0]}),
    case("ApplyPointwiseFunction: an arc under the straight threshold", 30, SQUARE, APF, "fn_bend",
         {"run_time": 1, "path_arc": 0.005}),
    case("ApplyComplexFunction by the defaults: straight, though f(1) = 1.1i", 30, CIRCLE, ACF, "fn_quarter"),
    case("ApplyComplexFunction: a quotient, a group under a lag", 30, GROUP, ACF, "fn_inverted",
         {"lag_ratio": 0.5}),
    case("ApplyComplexFunction along the arc given", 30, SQUARE, ACF, "fn_squash", {"path_arc": 0.7}),
    matrix_case("ApplyMatrix by the defaults: a 2x2 shear of a square", 90, SQUARE, [[1.0, 0.5], [0.0, 1.0]]),
    matrix_case("ApplyMatrix: 3x3 about a point, a turned triangle", 30, TRIANGLE,
                [[0.8, -0.6, 0.0], [0.6, 0.8, 0.0], [0.0, 0.0, 1.0]],
                {"run_time": 1, "about_point": [0.5, -1.0, 0.0]}),
    matrix_case("ApplyMatrix: a stretch of a group under a lag", 30, GROUP, [[1.5, 0.0], [0.25, 0.5]],
                {"run_time": 1, "lag_ratio": 0.5}),
    matrix_case("ApplyMatrix along an arc", 30, CIRCLE, [[0.0, -1.0], [1.0, 0.0]], {"run_time": 1, "path_arc": 1.5}),
    case("ApplyPointwiseFunctionToCenter as written: three seconds", 90, SQUARE, APC, "fn_toward"),
    case("ApplyPointwiseFunctionToCenter as written: a group under a lag", 30, GROUP, APC, "fn_toward",
         {"run_time": 1, "lag_ratio": 0.5}),
]

if __name__ == "__main__":
    try:
        manim.ApplyPointwiseFunctionToCenter(lambda p: p, manim.Square())
        sys.exit("the pinned ApplyPointwiseFunctionToCenter constructs now: record it as released")
    except TypeError:
        pass
    generate("v5_transform_pointwise", CASES, __file__)
