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
function and the lag, on a lagged group's clock where it is a member (`Compiler.clock`,
as `movement_warp.py`). The arc's path is linear in its two ends, so the engine's carried
handles equal Manim's interpolation of each handle between the subject and the target.

- **A function that cannot be traced** is refused at the author's line with the tracer's
  reason, never sampled. For a shape whose points Python holds, the same frames come from
  a copy edited in its base state (`copy.apply_function(f)`) and a
  `ReplacementTransform(subject, copy)`.
- **A function that moves `z`** is refused: a node's warp maps its plane's two coordinates
  and holds each point's z. A function that reads `z` reads the point's depth as the clip
  starts; one whose z' is not z itself (a matrix that scales z) is refused on a member
  not known to lie on z = 0 when it starts (`_warp.py`).
- **The target is made once**, at the start, as Manim's `begin` makes it: a value the
  function reads (a tracker) is taken then, its live read captured at the clip's start;
  one that reads the scene's time is refused.
- **Numbers stay expressions**: `path_arc`, `about_point`, the matrix and the arc axis's
  `z` may be expressions. What planarity reads must be 0 by its form: the axis's `x` and
  `y`, and the matrix's `z` row (`(0, 0, 1)`, or `(0, 0, m)` about a point at `z = 0`).
- **Handles** are carried with their anchors, as `VMobject.apply_function` carries them;
  the settings are the subject's, for its whole family, as Manim applies the function to
  the subject (`_warp.receiver_smooths`). A subject that smooths after applying functions
  (`make_smooth_after_applying_functions`, a plane's and a plotted graph's default) builds where it is
  straight lines cut finely (`_warp.finely_cut_lines`: a prepared plane), and is refused elsewhere: Manim
  moves its family's handles toward the smoothed target's, which no map of each point
  gives; the same frames come from `ReplacementTransform(subject,
  subject.copy().apply_function(f))`. A handle factor other than Manim's 0.01 is refused,
  and so is a subject that is not a `VMobject` (a `Group`, whose handles Manim maps as
  points) unless the map is affine (`ApplyMatrix`).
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
from palladion.mobject.lag import lagged
from palladion.rate import smooth

from ._base import ManimAnimation
from ._complex import Traced, traced_complex
from ._warp import (WarpRefused, Z, affine_map, bind, captured, check_depth, finely_cut_lines, keeps_z, live_reads,
                    point_map, reads, receiver_smooths, smoothing_keeps, warped, zero)
from .recorded import Recorded

# Manim's (utils/paths.py, constants.py).
STRAIGHT_PATH_THRESHOLD = 0.01
DEFAULT_POINTWISE_FUNCTION_RUN_TIME = 3.0
_X, _Y, _ALPHA = X.param(0), X.param(1), X.param(2)


def _refused(what: str, e: Exception):
    return TypeError(f"{what}: its function cannot be traced into the warp's map, so it is refused rather than "
                     f"sampled: {str(e).rstrip('.')}. For a shape whose points Python holds, the same frames come "
                     "from a copy edited in its base state (copy.apply_function(f)) and "
                     "ReplacementTransform(subject, copy); a function written with numpy's functions on its argument "
                     "(a branch as np.where) traces")


def traced_point(function, what: str) -> tuple:
    """`function` of a point `[x, y, z]` as three expressions of the map's parameters 0,
    1 and 3; raises with the tracer's reason."""
    if not callable(function):
        raise TypeError(f"{what}: the function maps a point to a point, not {type(function).__name__}")
    try:
        out = function(np.array([_X, _Y, Z], dtype=object))
        out = [X.lift(o) for o in np.asarray(out, dtype=object).reshape(-1)]
    except Exception as e:  # what the tracer met: its own reason, kept as the cause
        raise _refused(what, e) from e
    if len(out) != 3:
        raise ValueError(f"{what}: the function gives a point of 3 coordinates, got {len(out)}")
    return tuple(out)


def traced_point_map(function, what: str, depth: float | None = None):
    """`function` as a plane's map: `(x', y')` of parameters 0, 1 and the depth 3; raises
    with the tracer's reason, or where it moves `z`. Without `depth`, `((x', y'), plane)`:
    whether it keeps z only on the plane z = 0 (`_warp.keeps_z`); with the depth of a plane
    the compile knows, `(x', y')`, refused where it would move z there."""
    out = traced_point(function, what)
    plane = keeps_z(out[2], what)
    if depth is None:
        return out[:2], plane
    if plane and depth != 0:
        raise NotImplementedError(f"{what}: its function keeps z only on the plane z = 0 (z' = {out[2]!r}), and the "
                                  f"outline lies at z = {depth}: it would move z, which a node's warp cannot; give "
                                  "the function z' = z")
    return out[:2]


def _number(v, what: str, name: str):
    """`v` as a float, or the expression it is."""
    if isinstance(v, X.Expr):
        return v
    try:
        return float(v)
    except (TypeError, ValueError):
        raise TypeError(f"{what}: {name} is a number or an expression, not {v!r}") from None


def _vector(v, what: str, name: str) -> list:
    """`v` as 3 numbers or expressions."""
    a = np.asarray(v, dtype=object).reshape(-1)
    if a.shape == (2,):
        a = np.append(a, 0.0)
    if a.shape != (3,):
        raise ValueError(f"{what}: {name} is a vector of 3 numbers, not {v!r}")
    out = [_number(c, what, name) for c in a]
    if not all(isinstance(c, X.Expr) or math.isfinite(c) for c in out):
        raise ValueError(f"{what}: {name} is a vector of 3 finite numbers, not {v!r}")
    return out


def _arc_sign(path_arc_axis, what: str):
    """+1 for an arc about OUT, -1 about IN (Manim's `normalize(axis, fall_back=OUT)`), an
    expression of the axis's `z` where it is one."""
    x, y, z = _vector(path_arc_axis, what, "path_arc_axis")
    if not (zero(x) and zero(y)):
        raise NotImplementedError(f"{what}: an arc about {(x, y, z)} leaves the plane; a warp's arc turns about OUT "
                                  "(or IN), in its node's plane, so the axis's x and y are 0 by their form")
    if isinstance(z, X.Expr):
        return X.where(z < 0.0, -1.0, 1.0)
    return -1.0 if z < 0 else 1.0


def path_map(image, path_arc, sign) -> tuple:
    """Manim's `path_func(start, end, alpha)` of the point `(x, y)` (params 0, 1) and its
    `image`, `alpha` param 2: `straight_path`'s `interpolate`, or `path_along_arc`'s turn
    about the centre of the arc through both. An expression `path_arc` takes Manim's
    branches (the straight path under 0.01, no offset at π) as conditions."""
    fx, fy = image
    straight = (1 - _ALPHA) * _X + _ALPHA * fx, (1 - _ALPHA) * _Y + _ALPHA * fy
    traced = isinstance(path_arc, X.Expr)
    if not traced and abs(path_arc) < STRAIGHT_PATH_THRESHOLD:
        return straight
    vx, vy = fx - _X, fy - _Y
    cx, cy = _X + 0.5 * vx, _Y + 0.5 * vy
    if traced or path_arc != math.pi:
        t = (X.tan if traced else math.tan)(path_arc / 2)
        ox, oy = cx + (-sign * (vy / 2.0)) / t, cy + (sign * (vx / 2.0)) / t  # cross(axis, v / 2) / tan
        if traced:
            at_pi = X.eq(path_arc, math.pi)
            ox, oy = X.where(at_pi, cx, ox), X.where(at_pi, cy, oy)
        cx, cy = ox, oy
    turn = sign * (_ALPHA * path_arc)
    c, s = X.cos(turn), X.sin(turn)
    dx, dy = _X - cx, _Y - cy
    arc = cx + (dx * c - dy * s), cy + (dx * s + dy * c)
    if not traced:
        return arc
    near = abs(path_arc) < STRAIGHT_PATH_THRESHOLD
    return X.where(near, straight[0], arc[0]), X.where(near, straight[1], arc[1])


def number_text(x) -> str:
    """`x` as a remedy writes it, exactly: an integer bare, else the float's repr (which
    reads back to the same float)."""
    f = float(x)
    return str(int(f)) if f.is_integer() else repr(f)


def rate_name(rate) -> str | None:
    """The name an author writes for `rate`: one of `palladion.rate`'s functions by its
    name, else None (a lambda, or a function made by another: the remedy says to pass the
    same function)."""
    import palladion.rate as R

    name = getattr(rate, "__name__", None)
    return name if isinstance(name, str) and name.isidentifier() and getattr(R, name, None) is rate else None


class _PointwiseWarp(ManimAnimation):
    """A `Transform` to the subject's image under a function, as a warp of each drawn
    member: its map is the subclass's `_image` (two expressions of params 0 and 1) on
    Manim's path between a point and its image."""

    def __init__(self, mobject, *, run_time, path_func=None, path_arc=0, path_arc_axis=(0.0, 0.0, 1.0),
                 path_arc_centers=None, replace_mobject_with_target_in_scene: bool = False, rate_func=smooth,
                 lag_ratio: float = 0.0, reverse_rate_function: bool = False, name: str | None = None,
                 remover: bool = False, suspend_mobject_updating: bool | None = None, introducer: bool = False,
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
        self.path_arc, self.path_arc_axis = _number(path_arc, what, "path_arc"), path_arc_axis
        straight = not isinstance(self.path_arc, X.Expr) and abs(self.path_arc) < STRAIGHT_PATH_THRESHOLD
        # Manim's path_along_arc returns the straight path below the threshold before it
        # reads the axis.
        self._sign = 1.0 if straight else _arc_sign(path_arc_axis, what)

    def _set_up(self):
        # Manim's drawn members, in its order: the units a lag staggers. A member that
        # smooths its handles after a function is refused (the module's docstring).
        what = type(self).__name__
        if receiver_smooths(self.mobject, what, affine=self._affine, site=self.site) and not (
                (smoothing_keeps if self._affine else finely_cut_lines)(self.mobject.family_members_with_points())):
            args, note = self._remedy_args()
            cut = ("Cut its lines first, before the timeline, and it builds: `mob.prepare_for_nonlinear_transform()`. "
                   if not self._affine and hasattr(self.mobject, "prepare_for_nonlinear_transform")
                   and all(len(m.points) == 4 for m in self.mobject.family_members_with_points()
                           if getattr(m, "_PATH", False)) else "")
            raise WarpRefused(
                "MANIM_FORM_UNSUPPORTED",
                f"{what}: {self.mobject!r} smooths its handles after applying a function "
                "(make_smooth_after_applying_functions), and smoothing changes them (a corner, a curve, a glyph), so "
                "Manim moves its family's handles toward the smoothed target's, which no map of each point gives. "
                f"{cut}To move each point as the function sends it, corners kept, make it with "
                "`make_smooth_after_applying_functions=False`. The same frames as Manim's come from a morph to a copy mapped and smoothed as its target is: "
                f"`target = mob.copy()`, then `VGroup(*target.family_members_with_points()).{self._remedy_map()}"
                f".make_smooth()`, then `ReplacementTransform(mob, target, {args})` in its place (mob being "
                f"{self.mobject!r}; later reads read `target`{note}). The copy is of mob as authored, where Manim "
                "copies it when the animation begins: where the timeline changed mob before this animation, make "
                "the same changes on the copy before mapping it (after `mob.animate.shift(v)`, "
                "`target = mob.copy().shift(v)`)", *self.site)
        return lagged(self.mobject, warped(self, self.mobject.family_members_with_points()), self.lag_ratio)

    def _remedy_map(self) -> str:
        """The map, as the call that applies it to a copy's members (the smoothing refusal)."""
        return "apply_function(f)"

    def _remedy_args(self) -> tuple[str, str]:
        """This animation's arguments as `ReplacementTransform` takes them, and a note for
        what the text cannot spell: its run time (exactly: `2/3` stays 20 frames on Manim's
        clock), and its rate function, lag, reversal and arc (signed about OUT) where they
        are not the defaults."""
        given, note = [f"run_time={number_text(self.run_time)}"], ""
        if self.rate_func is not smooth:
            name = rate_name(self.rate_func)
            given.append(f"rate_func={name or 'rate_func'}")
            if name is None:
                note = f", rate_func being the rate function given to {type(self).__name__}"
        if self.lag_ratio:
            given.append(f"lag_ratio={number_text(self.lag_ratio)}")
        if self.reverse_rate_function:
            given.append("reverse_rate_function=True")
        if not isinstance(self.path_arc, X.Expr) and abs(self.path_arc) >= STRAIGHT_PATH_THRESHOLD:
            given.append(f"path_arc={float(self.path_arc) * float(self._sign)!r}")
        return ", ".join(given), note

    _affine = False  # whether every map of the class is affine (`receiver_smooths`)
    _plane_only = False  # whether the map keeps z only on z = 0 (`_warp.keeps_z`)

    def _check(self, compiler) -> None:
        check_depth(self, compiler, type(self).__name__, "its function", reads_z=reads(self._image, 3),
                    plane_only=self._plane_only)

    def _write_clips(self, compiler, interval) -> None:
        members = self._ready()
        # Manim makes the target once, at `begin`: what the function reads is taken then.
        if any(e.op == X.Op.Time for e in live_reads(self._image)):
            raise NotImplementedError(f"{type(self).__name__}: its function reads the scene's time, and Manim makes "
                                      "its target once, when the animation starts: read a value captured then, or "
                                      "warp with a Homotopy, whose map Manim applies at every frame")
        image = captured(self._image)
        path = path_map(image, self.path_arc, self._sign)
        for member, i, n in members:
            def fn(p, x, y, i=i, n=n, member=member):  # the traced path, its progress the member's alpha
                return point_map(path, member, x, y, {2: self.alpha(p, i, n)}, type(self).__name__)

            compiler.warp(member.node, fn, during=compiler.clock(self))


class ApplyPointwiseFunction(_PointwiseWarp):
    """Moves each point of `mobject` to `function(point)`, straight or along `path_arc`."""

    def __init__(self, function, mobject, run_time=DEFAULT_POINTWISE_FUNCTION_RUN_TIME, **kwargs):
        super().__init__(mobject, run_time=run_time, **kwargs)
        self.function = function
        self._image, self._plane_only = traced_point_map(function, type(self).__name__)
        # An affine map (a matrix written as a function): Manim's handles agree carried or as points.
        self._affine = affine_map(self._image)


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
        try:  # Manim's `complex(x, y)`: the point's z is not read
            self._image = traced_complex(function, Traced(_X, _Y))
        except Exception as e:
            raise _refused(what, e) from e
        self._affine = affine_map(self._image)  # `a * z + b`

    def _remedy_map(self) -> str:
        return "apply_complex_function(f)"


class ApplyMatrix(ApplyPointwiseFunction):
    """Applies `matrix` (2x2 or 3x3) to `mobject` about `about_point`; a shear included."""

    _affine = True

    def __init__(self, matrix, mobject, about_point=(0.0, 0.0, 0.0), **kwargs):
        what = type(self).__name__
        m = self.initialize_matrix(matrix)
        a = _vector(about_point, what, "about_point")
        self.matrix, self.about_point = m, np.array(a, dtype=object if _has_expr(a) else float)
        # Planarity: z' = m20 (x - a0) + m21 (y - a1) + m22 (z - a2) + a2 is z's own
        # function, 0 at z = 0 by its form: the row (0, 0, 1), or (0, 0, m22) about a2 = 0.
        keeps = zero(m[2, 0]) and zero(m[2, 1]) and (_one(m[2, 2]) or zero(a[2]))
        if not keeps:
            raise NotImplementedError(f"{what}: its matrix moves z (row {list(m[2])} about {tuple(a)}); a node's warp "
                                      "maps the two coordinates of its plane, so the z row is (0, 0, 1), or "
                                      "(0, 0, m) about a point at z = 0, by its form")

        def func(p):  # Manim's np.dot(p - about_point, matrix.T) + about_point
            v = (p[0] - a[0], p[1] - a[1], p[2] - a[2])
            z = p[2] if _one(m[2, 2]) else m[2, 2] * p[2]
            return [sum(_terms(v, m[r])) + a[r] for r in (0, 1)] + [z]

        super().__init__(func, mobject, **kwargs)
        self._affine = True

    def _remedy_map(self) -> str:
        # Manim's ApplyMatrix is ApplyPointwiseFunction of the matrix's map, so its target is
        # `apply_function`'s of that map, smoothed: written with the matrix's numbers
        if self.matrix.dtype == object or self.about_point.dtype == object:
            return "apply_function(lambda p: np.dot(p - about_point, matrix3x3.T) + about_point)"
        m = "[" + ", ".join("[" + ", ".join(number_text(v) for v in row) + "]" for row in self.matrix) + "]"
        a = "[" + ", ".join(number_text(v) for v in self.about_point) + "]"
        return f"apply_function(lambda p: np.dot(p - np.array({a}), np.array({m}).T) + np.array({a}))"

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


def _one(v) -> bool:
    return not isinstance(v, X.Expr) and v == 1


def _has_expr(matrix) -> bool:
    return any(isinstance(v, X.Expr) for v in np.asarray(matrix, dtype=object).reshape(-1))


def _terms(v, row):
    """`v_j · row_j` for the terms a constant 0 does not cancel."""
    out = [v[j] * row[j] for j in range(3) if not (zero(row[j]) or zero(v[j]))]
    return out or [0.0]


class MatrixTransform(ApplyMatrix):
    """Root I1's name for `ApplyMatrix`: applies `matrix` to `mobject` about `about_point`."""


class ApplyPointwiseFunctionToCenter(Recorded):
    """Moves `mobject` so that its centre goes to `function(centre)`, the centre as it
    stands when the animation starts (the pinned class cannot be constructed; this is it
    as written)."""

    def __init__(self, function, mobject, run_time=DEFAULT_POINTWISE_FUNCTION_RUN_TIME, *, path_arc=0,
                 **kwargs):
        if not callable(function):
            raise TypeError(f"{type(self).__name__}: the function maps a point to a point, not "
                            f"{type(function).__name__}")
        if isinstance(path_arc, X.Expr) or path_arc:
            raise NotImplementedError(f"{type(self).__name__}: a move along an arc is not this recorded move's; "
                                      "give no path_arc")
        super().__init__(mobject, run_time=run_time, **kwargs)
        self.function = function
        self._image = traced_point(function, type(self).__name__)

    def _record(self, target) -> None:
        from palladion.mobject import at_start

        c = at_start(self.mobjects[0]).get_center()
        target.move_to(list(bind(self._image, {0: c[0], 1: c[1], 3: c[2]})))


__all__ = ["ApplyComplexFunction", "ApplyMatrix", "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter",
           "MatrixTransform"]
