"""Manim's pointwise transforms as warps (C3 V5, M4; AD8): `ApplyPointwiseFunction`,
`ApplyComplexFunction`, `ApplyMatrix` (and root I1's name for it, `MatrixTransform`), and
`ApplyPointwiseFunctionToCenter`.

Ported from `manim/animation/transform.py` and `manim/utils/paths.py` of Manim CE 0.20.1
(MIT; licences and what changed in NOTICE.md beside this file). Manim makes a target once,
at `begin`, by applying the function to a copy of the subject (`VMobject.apply_function`:
each handle carried with its anchor), then moves every point from where it was to its
image along `path_func`: straight, or along an arc of `path_arc` (`path_along_arc`).
Here that path is the map of one warp clip per drawn member, traced once: the point `P`
captured at the clip's start, its image `f(P)`, and the member's progress under the rate
function and the lag. The arc's path is linear in its two ends, so the engine's carried
handles equal Manim's interpolation of each handle between the subject and the target.

- **A function that cannot be traced** is refused at the author's line with the tracer's
  reason, never sampled. For a shape whose points Python holds, the same frames come from
  a copy edited in its base state (`copy.apply_function(f)`) and a
  `ReplacementTransform(subject, copy)`.
- **A function that moves `z`** is refused: a node's warp maps its plane's two coordinates.
- **`ApplyComplexFunction` moves points straight unless `path_arc` is given**, as the
  pinned release does: its `_init_path_func` (which would take the arc from the
  function's value at 1) is never called there (`transform.py:694`; `Transform` sets its
  path in a property setter, `:171`).
- **`ApplyPointwiseFunctionToCenter`** cannot be constructed in the pinned release (its
  `__init__` passes `ApplyPointwiseFunction` one argument where it takes two,
  `transform.py:536`); this is the class as written: the subject moved, as Manim's
  `move_to` moves it, to the function of its centre when the animation starts, in
  `ApplyPointwiseFunction`'s 3 s. It is a move, recorded on the subject's `.animate`
  chain (`recorded.py`), not a warp.
- `path_func` (a Python function per frame) and `path_arc_centers` are refused, naming
  `path_arc`; an arc about an axis out of the plane is refused.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.rate import smooth

from ._base import ManimAnimation
from ._complex import Traced, traced_complex
from .movement_warp import _bind
from .recorded import Recorded

# Manim's (utils/paths.py, constants.py).
STRAIGHT_PATH_THRESHOLD = 0.01
DEFAULT_POINTWISE_FUNCTION_RUN_TIME = 3.0
_X, _Y, _ALPHA = X.param(0), X.param(1), X.param(2)


def _zero(e) -> bool:
    """Whether `e` is 0 by its form: a constant 0, a product with one, a sum of them."""
    if not isinstance(e, X.Expr):
        return e == 0
    if e.op == X.Op.Const:
        return e.value == 0.0
    if e.op == X.Op.Mul:
        return _zero(e.args[0]) or _zero(e.args[1])
    if e.op in (X.Op.Add, X.Op.Sub):
        return _zero(e.args[0]) and _zero(e.args[1])
    if e.op in (X.Op.Neg, X.Op.Div):
        return _zero(e.args[0])
    return False


def _refused(what: str, e: Exception):
    return TypeError(f"{what}: its function cannot be traced into the warp's map, so it is refused rather than "
                     f"sampled: {str(e).rstrip('.')}. For a shape whose points Python holds, the same frames come from a copy edited in "
                     "its base state (copy.apply_function(f)) and ReplacementTransform(subject, copy); a function "
                     "written with numpy's functions on its argument (a branch as np.where) traces")


def traced_point_map(function, what: str) -> tuple:
    """`function` of a point `[x, y, 0]` as the two expressions `(x', y')` of the map's
    parameters 0 and 1; raises with the tracer's reason, or where it moves `z`."""
    if not callable(function):
        raise TypeError(f"{what}: the function maps a point to a point, not {type(function).__name__}")
    try:
        out = function(np.array([_X, _Y, 0.0], dtype=object))
        out = [X.lift(o) for o in np.asarray(out, dtype=object).reshape(-1)]
    except Exception as e:  # what the tracer met: its own reason, kept as the cause
        raise _refused(what, e) from e
    if len(out) != 3:
        raise ValueError(f"{what}: the function gives a point of 3 coordinates, got {len(out)}")
    if not _zero(out[2]):
        raise NotImplementedError(f"{what}: its function moves z (z' = {out[2]!r} at z = 0); a node's warp maps the "
                                  "two coordinates of its plane: keep z")
    return out[0], out[1]


def _arc_sign(path_arc_axis, what: str) -> float:
    """+1 for an arc about OUT, -1 about IN (Manim's `normalize(axis, fall_back=OUT)`)."""
    a = np.asarray(path_arc_axis, dtype=float).reshape(-1)
    if a.shape != (3,) or not np.all(np.isfinite(a)):
        raise ValueError(f"{what}: path_arc_axis is a vector of 3 numbers, not {path_arc_axis!r}")
    if a[0] != 0 or a[1] != 0:
        raise NotImplementedError(f"{what}: an arc about {tuple(a)} leaves the plane; a warp's arc turns about OUT "
                                  "(or IN), in its node's plane")
    return -1.0 if a[2] < 0 else 1.0


def path_map(image, path_arc: float, sign: float) -> tuple:
    """Manim's `path_func(start, end, alpha)` of the point `(x, y)` (params 0, 1) and its
    `image`, `alpha` param 2: `straight_path`'s `interpolate`, or `path_along_arc`'s turn
    about the centre of the arc through both."""
    fx, fy = image
    if abs(path_arc) < STRAIGHT_PATH_THRESHOLD:
        return (1 - _ALPHA) * _X + _ALPHA * fx, (1 - _ALPHA) * _Y + _ALPHA * fy
    vx, vy = fx - _X, fy - _Y
    cx, cy = _X + 0.5 * vx, _Y + 0.5 * vy
    if path_arc != math.pi:
        t = math.tan(path_arc / 2)
        cx, cy = cx + (-sign * (vy / 2.0)) / t, cy + (sign * (vx / 2.0)) / t  # cross(axis, v / 2) / tan
    turn = sign * (_ALPHA * path_arc)
    c, s = X.cos(turn), X.sin(turn)
    dx, dy = _X - cx, _Y - cy
    return cx + (dx * c - dy * s), cy + (dx * s + dy * c)


class _PointwiseWarp(ManimAnimation):
    """A `Transform` to the subject's image under a function, as a warp of each drawn
    member: its map is the subclass's `_image` (two expressions of params 0 and 1) on
    Manim's path between a point and its image."""

    def __init__(self, mobject, *, run_time, path_func=None, path_arc: float = 0, path_arc_axis=(0.0, 0.0, 1.0),
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, rate_func=smooth,
                 lag_ratio: float = 0.0, reverse_rate_function: bool = False, name: str | None = None,
                 remover: bool = False, suspend_mobject_updating: bool = True, introducer: bool = False,
                 key: str | None = None):
        what = type(self).__name__
        if path_func is not None:
            raise NotImplementedError(f"{what}: a path_func is Python run per frame; the warp moves points straight "
                                      "or along an arc: give path_arc")
        if path_arc_centers is not None:
            raise NotImplementedError(f"{what}: path_arc_centers (Manim's path_along_circles) is not available; the "
                                      "warp moves points straight or along an arc: give path_arc")
        if replace_mobject_with_target_in_scene:
            raise NotImplementedError(f"{what}: replace_mobject_with_target_in_scene puts Manim's target copy in the "
                                      "subject's place, a copy nothing here holds: the subject itself ends warped")
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio,
                         reverse_rate_function=reverse_rate_function, name=name, remover=remover,
                         suspend_mobject_updating=suspend_mobject_updating, introducer=introducer, key=key)
        self.path_arc, self.path_arc_axis = float(path_arc), path_arc_axis
        self._sign = _arc_sign(path_arc_axis, what)

    def _set_up(self):
        # Manim's drawn members, in its order: the units a lag staggers.
        return [m.node for m in self.mobject.family_members_with_points()]

    def _write_clips(self, compiler, interval) -> None:
        nodes = self._ready()
        path = path_map(self._image, self.path_arc, self._sign)
        n = len(nodes)
        for i, node in enumerate(nodes):
            def fn(p, x, y, i=i):  # the traced path, its progress the member's alpha
                return _bind(path, {0: x, 1: y, 2: self.alpha(p, i, n)})

            compiler.warp(node, fn, during=interval)


class ApplyPointwiseFunction(_PointwiseWarp):
    """Moves each point of `mobject` to `function(point)`, straight or along `path_arc`."""

    def __init__(self, function, mobject, run_time=DEFAULT_POINTWISE_FUNCTION_RUN_TIME, **kwargs):
        super().__init__(mobject, run_time=run_time, **kwargs)
        self.function = function
        self._image = traced_point_map(function, type(self).__name__)


class ApplyComplexFunction(_PointwiseWarp):
    """Moves each point `z = x + yi` of `mobject` to `function(z)`; straight unless
    `path_arc` is given, as the pinned release runs it."""

    def __init__(self, function, mobject, **kwargs):
        kwargs.setdefault("run_time", 1.0)
        super().__init__(mobject, **kwargs)
        what = type(self).__name__
        if not callable(function):
            raise TypeError(f"{what}: the function maps a complex number to one, not {type(function).__name__}")
        self.function = function
        try:
            self._image = traced_complex(function, Traced(_X, _Y))
        except Exception as e:
            raise _refused(what, e) from e


class ApplyMatrix(ApplyPointwiseFunction):
    """Applies `matrix` (2x2 or 3x3) to `mobject` about `about_point`; a shear included."""

    def __init__(self, matrix, mobject, about_point=(0.0, 0.0, 0.0), **kwargs):
        what = type(self).__name__
        m = self.initialize_matrix(matrix)
        a = np.asarray(about_point, dtype=float).reshape(-1)
        if a.shape != (3,):
            raise ValueError(f"{what}: about_point is a point of 3 numbers, not {about_point!r}")
        self.matrix, self.about_point = m, a
        if not (_zero(m[2, 0]) and _zero(m[2, 1]) and -a[2] * m[2, 2] + a[2] == 0):
            raise NotImplementedError(f"{what}: its matrix moves z (row {list(m[2])} about {tuple(a)}); a node's warp "
                                      "maps the two coordinates of its plane: keep z")

        def func(p):  # Manim's np.dot(p - about_point, matrix.T) + about_point, z kept
            v = (p[0] - a[0], p[1] - a[1], -a[2])
            return [sum(_terms(v, m[r])) + a[r] for r in (0, 1)] + [0.0]

        super().__init__(func, mobject, **kwargs)

    @staticmethod
    def initialize_matrix(matrix) -> np.ndarray:
        m = np.array(matrix, dtype=object if _has_expr(matrix) else float)
        if m.shape == (2, 2):
            full = np.identity(3).astype(m.dtype)
            full[:2, :2] = m
            m = full
        elif m.shape != (3, 3):
            raise ValueError("Matrix has bad dimensions")
        return m


def _has_expr(matrix) -> bool:
    return any(isinstance(v, X.Expr) for v in np.asarray(matrix, dtype=object).reshape(-1))


def _terms(v, row):
    """`v_j · row_j` for the terms a constant 0 does not cancel."""
    out = [v[j] * row[j] for j in range(3) if not (_zero(row[j]) or _zero(v[j]))]
    return out or [0.0]


class MatrixTransform(ApplyMatrix):
    """Root I1's name for `ApplyMatrix`: applies `matrix` to `mobject` about `about_point`."""


class ApplyPointwiseFunctionToCenter(Recorded):
    """Moves `mobject` so that its centre goes to `function(centre)`, the centre as it
    stands when the animation starts (the pinned class cannot be constructed; this is it
    as written)."""

    def __init__(self, function, mobject, run_time=DEFAULT_POINTWISE_FUNCTION_RUN_TIME, *, path_arc: float = 0,
                 **kwargs):
        if not callable(function):
            raise TypeError(f"{type(self).__name__}: the function maps a point to a point, not "
                            f"{type(function).__name__}")
        if path_arc:
            raise NotImplementedError(f"{type(self).__name__}: a move along an arc is not this recorded move's; "
                                      "give no path_arc")
        super().__init__(mobject, run_time=run_time, **kwargs)
        self.function = function
        self._image = traced_point_map(function, type(self).__name__)

    def _record(self, target) -> None:
        from palladion.mobject import at_start

        c = at_start(self.mobjects[0]).get_center()
        image = [_bind((e,), {0: c[0], 1: c[1]})[0] for e in self._image]
        target.move_to([image[0], image[1], c[2]])


__all__ = ["ApplyComplexFunction", "ApplyMatrix", "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter",
           "MatrixTransform"]
