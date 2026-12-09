"""Function graphs: `ParametricFunction` (also as `ParametricCurve`), `FunctionGraph` and
`ImplicitFunction` (C3 V7, M2).

Ported from `manim/mobject/graphing/functions.py` of Manim CE 0.20.1 (MIT: the licences
of 3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md): the parameters, their defaults,
the sample parameters (`np.arange` by the step, through the scaling, split at each
declared discontinuity less and plus `dt`) and the smoothing of the points through them.

**The curve is the engine's.** A function that traces (arithmetic, numpy's ufuncs, a
tracker's value) becomes a core `ParametricCurve`, which the engine samples at every
frame's tolerance under a certificate and breaks where the function breaks (`tan x`,
`1/x`, `floor x`), so nothing joins across a pole. One that cannot be traced (it needs a
number: `math.tan`, a branch, `.real`), or a plot given `samples=n`, is sampled once at
build into a core `SampledCurve` of points (root I2's closure), its pieces split at the
declared discontinuities. A function that reads a tracker is re-realized per frame; one
of constants once.

**Near a pole the drawn path is clipped:** the engine cuts a plot's polyline to a box
2^8 frames wide and high about the frame's centre, through the plot's world transform,
so the box follows the camera and no pan or pull-back can show the cut. A plot whose
points must reach farther than 128 frame heights from the view's centre is drawn only
to there: give it a parameter range that stays inside, or move the view to it.

**Reads are Manim's points.** Placement, `points` and the areas built on a graph read the
control points Manim's construction gives (the function at Manim's sample parameters,
joined as corners and smoothed), computed in Python when first read and carried through
the node's transform as edits move it (`mobject/frame.py`). A function that reads a
tracker has no constant points: such a read raises, naming `axes.i2gp(x, graph)`, a
point that follows the tracker.
"""

from __future__ import annotations

from typing import Callable

import numpy as np

from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve
from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject import Mobject, VMobject
from palladion.mobject.frame import frame_of
from palladion.theme.colors import PURE_YELLOW
from palladion.theme.default import current_theme

from ._values import constant, contains_expr, varies
from .scale import LinearBase

DEFAULT_SAMPLES = 1024


_PLACEMENT_LIMIT = 2 ** 22  # points of Manim's placement grid computed at construction at most


class _ZRefused(NotImplementedError):
    """A curve with a z: the refusal is its own, not a callback's NotImplementedError."""


def _z_refused(name: str) -> _ZRefused:
    return _ZRefused(f"{name}: a 3D curve (z set) needs Curve3D, which is not evaluated yet")


def _planar(p, name: str) -> tuple:
    """A point's x and y: a missing z is 0, and a z that is not the number 0 is refused
    (the engine draws 2D curves), on every path alike."""
    seq = list(p) if not isinstance(p, Expr) else [p]
    if len(seq) == 3:
        z = constant(seq[2])
        if z is None or z != 0:
            raise _z_refused(name)
        seq = seq[:2]
    return tuple(seq)


def _planar_rows(out, n: int, name: str):
    """A vectorized function's x and y rows over n parameters, its z as `_planar`'s."""
    rows = list(out)
    if len(rows) == 3:
        z = rows[2]
        if varies(z) or np.any(np.asarray(z, dtype=float) != 0):
            raise _z_refused(name)
    return np.broadcast_to(rows[0], (n,)), np.broadcast_to(rows[1], (n,))


def _reads_varying(node) -> bool:
    """Whether a traced curve reads a value that varies (a tracker, an input, time)."""
    from palladion.ir.schema_fb import ExprOp as Op

    if not isinstance(node, CoreCurve):
        return False  # a sampled curve holds numbers
    return any(isinstance(c, Expr) and any(leaf.op in (Op.Read, Op.RuntimeInput, Op.Time) for leaf in X.leaves(c))
               for c in node.components)


class _Deferred:
    """A placement failure kept for the reads that need it: its class, its arguments and
    where it was raised, never the instance (its traceback holds the frames)."""

    def __init__(self, e: Exception) -> None:
        import traceback

        self.cls, self.args = type(e), e.args
        self.where = "".join(traceback.format_exception(e)).rstrip()

    def raise_(self):
        try:
            fresh = self.cls(*self.args)
        except Exception:  # noqa: BLE001 -- a class that will not take its own arguments back
            fresh = ValueError(*self.args)
        fresh.add_note("raised when the plot's placement points were computed, at construction:\n" + self.where)
        raise fresh


class ParametricFunction(Mobject):
    """A parametric curve `function(t) -> (x, y, z)` over `t_range` (Manim's)."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True  # placement reduces the anchors, as for a VMobject

    def __init__(self, function: Callable, t_range=(0, 1), scaling=LinearBase(), dt: float = 1e-8,
                 discontinuities=None, use_smoothing: bool = True, use_vectorized: bool = False, *,
                 samples: int | None = None, key: str | None = None, **style):
        def internal_parametric_function(t):
            out = function(t)
            # A vectorized function's rows may mix arrays and a number (a constant z).
            return out if contains_expr(out) or use_vectorized else np.asarray(out)

        self.function = internal_parametric_function
        if len(t_range) == 2:
            t_range = (*t_range, 0.01)
        self.scaling = scaling
        self.dt = dt
        self.discontinuities = discontinuities
        self.use_smoothing = use_smoothing
        self.use_vectorized = use_vectorized
        t_min, t_max, self.t_step = t_range
        # A constant expression at an end is its number.
        self.t_min, self.t_max = (v if constant(v) is None else constant(v) for v in (t_min, t_max))
        node = self._curve_node(samples, key)
        self._reads_varying = self._ranged() or _reads_varying(node)
        # What placement reads, fixed now: a function that reads another handle (a plot's
        # axes, through c2p) gives the points it gives at construction, as in Manim. A
        # failure of that grid (a range too long for its step, a function that fails where
        # the drawn samples do not fall) is kept and raised by the first read that needs it.
        try:
            self._manim_points = self._generate_points()
        except Exception as e:  # noqa: BLE001 -- raised afresh at each read that needs it
            self._manim_points = _Deferred(e)
        super().__init__(node)
        self._init_style(**style)

    def _init_style(self, fill_color=None, fill_opacity=None, stroke_color=None, stroke_opacity=None,
                    stroke_width=None, *, color=None, z_index=0) -> None:
        """VMobject's keywords and defaults (the current theme's paint)."""
        theme = current_theme()
        self.set_color(theme.color if color is None else color, family=False)
        self.set_fill(fill_color, theme.fill_opacity if fill_opacity is None else fill_opacity, family=False)
        self.set_stroke(stroke_color, theme.stroke_width if stroke_width is None else stroke_width,
                        theme.stroke_opacity if stroke_opacity is None else stroke_opacity, family=False)
        if z_index:
            self.z_index = z_index

    # -- the node ------------------------------------------------------------------------
    def _boundary_times(self) -> list:
        """Manim's pieces: the range, less `dt` either side of each discontinuity in it, in
        the direction the range is given."""
        if self.discontinuities is None:
            return [self.t_min, self.t_max]
        lo, hi = sorted((self.t_min, self.t_max))
        inside = np.array([t for t in self.discontinuities if lo <= t <= hi])
        times = np.array([lo, hi, *(inside - self.dt), *(inside + self.dt)])
        times.sort()
        return list(times if self.t_min <= self.t_max else times[::-1])

    def _ranged(self) -> bool:
        """Whether an end of the range varies (a tracker's value: the reveal)."""
        return varies((self.t_min, self.t_max))

    def _curve_node(self, samples, key):
        scale = self.scaling.function
        name = type(self).__name__
        theme = current_theme()  # the stroke every path the vocabulary builds states (Manim's)
        stroke = dict(join=theme.line_join, cap=theme.line_cap, miter_limit=theme.miter_limit)
        if self._ranged():
            # The range's ends are values that vary: the curve is traced over the unit
            # parameter, mapped onto the range inside the function.
            if samples is not None or self.discontinuities is not None:
                raise NotImplementedError(f"{name}: a range whose end varies is traced over the range as it moves; "
                                          "samples= and discontinuities= take a range of numbers")
            a, b = self.t_min, self.t_max
            return CoreCurve(lambda u: _planar(self.function(scale(a + u * (b - a))), name), (0.0, 1.0), key=key,
                             type_name=name, **stroke)
        if samples is None:
            try:
                return CoreCurve(lambda u: _planar(self.function(scale(u)), name), (self.t_min, self.t_max), key=key,
                                 type_name=name, **stroke)
            except _ZRefused:
                raise
            except Exception:  # it needs a number (math, float(), a branch): sampled below; a real error shows there
                pass
        n = DEFAULT_SAMPLES if samples is None else int(samples)
        if n < 2:
            raise ValueError(f"a sampled curve has at least 2 samples, not {n}")
        times = self._boundary_times()
        rows: list = []
        for t1, t2 in zip(times[0::2], times[1::2], strict=True):
            if rows:  # a break between pieces: the engine starts a new run after a point that is not finite
                rows.append((np.nan, np.nan))
            ts = np.linspace(t1, t2, n)  # in the range's own direction
            if self.use_vectorized:
                out = self.function(scale(ts))
                points = [out] if varies(out) else list(zip(*_planar_rows(out, n, name), strict=True))
            else:
                points = [self.function(float(scale(t))) for t in ts]
            for p in points:
                if varies(p):
                    raise TypeError("a curve whose function needs a number cannot also read a value that varies: "
                                    "write the function with numpy's functions so it traces")
                x, y = _planar(p, name)
                rows.append((float(x), float(y)))
        return SampledCurve(lambda i: rows[int(i)], (0, len(rows) - 1), len(rows), key=key, type_name=name,
                            **stroke)

    # -- Manim's names ---------------------------------------------------------------------
    def get_function(self):
        return self.function

    def get_point_from_function(self, t):
        return self.function(t)

    # -- reads: Manim's control points -----------------------------------------------------
    def _generate_points(self):
        """Manim's `generate_points`, in the node's coordinates (where the curve is when
        made); a string saying why there are none where the function or the range reads
        a value that varies."""
        varying = (f"{type(self).__name__}: its function or its range reads a value that varies, so its points "
                   "are not numbers in Python: read a point of it as axes.i2gp(x, graph), which follows the value")
        if self._reads_varying:
            return varying
        name = type(self).__name__
        calc = VMobject()
        times = self._boundary_times()
        count = sum(abs(t2 - t1) for t1, t2 in zip(times[0::2], times[1::2], strict=True)) / abs(self.t_step)
        if not count <= _PLACEMENT_LIMIT:
            raise ValueError(f"{name}: Manim's placement points are the function at every step of {self.t_step} "
                             f"over the range, {count:.3g} of them: give the range a larger step to read placement")
        for t1, t2 in zip(times[0::2], times[1::2], strict=True):
            step = abs(self.t_step) if t2 >= t1 else -abs(self.t_step)  # along the range's direction
            t_range = np.array([*self.scaling.function(np.arange(t1, t2, step)), self.scaling.function(t2)])
            if self.use_vectorized:
                out = self.function(t_range)
                if varies(out):
                    return varying
                x, y = _planar_rows(out, len(t_range), name)
                points = np.stack([x, y, np.zeros(len(t_range))], axis=1).astype(float)
            else:
                values = [self.function(t) for t in t_range]
                if any(varies(p) for p in values):
                    return varying
                points = np.array([(*_planar(p, name), 0.0) for p in values], dtype=float)
            calc.start_new_path(points[0])
            calc.add_points_as_corners(points[1:])
        if self.use_smoothing:
            calc.make_smooth()
        return np.array(calc.points, dtype=float)

    def _varies(self) -> bool:
        """Whether the function or the range reads a value that varies (no constant points):
        from the traced curve and the range, not from the placement pass."""
        return self._reads_varying

    def _construction_points(self) -> np.ndarray:
        if isinstance(self._manim_points, str):
            raise TypeError(self._manim_points)
        if isinstance(self._manim_points, _Deferred):
            self._manim_points.raise_()
        return self._manim_points

    def _point_groups(self, anchors: bool) -> list:
        pts = self._construction_points()
        if len(pts) == 0:
            return []
        if anchors and len(pts) > 1:  # each cubic's two anchors, as a VMobject's (vmobject.py _anchor_array)
            pts = np.stack([pts[0::4], pts[3::4]], axis=1).reshape(-1, 3)
        return frame_of(self).map_groups([(pts, (None, None, None))])

    def _affine_own(self, func, L, about) -> None:
        if L is None:
            raise TypeError(f"{type(self).__name__}: a map that is not linear is a warp of the drawn curve (C3 AD8); "
                            "or plot the mapped function")
        super()._affine_own(func, L, about)

    @property
    def points(self) -> np.ndarray:
        """Manim's control points, where the curve now is (its owners' transforms applied)."""
        return self._own_points()

    @points.setter
    def points(self, value) -> None:
        Mobject._assign_points(self, value)

    def get_num_curves(self) -> int:
        return len(self._construction_points()) // 4

    def get_anchors(self) -> np.ndarray:
        """Manim's: each curve's start and end anchor, in turn."""
        pts = self.points
        if len(pts) == 1:
            return pts
        return np.array([p for pair in zip(pts[0::4], pts[3::4], strict=True) for p in pair])

    def get_subpaths(self) -> list:
        calc = VMobject()
        calc._set_points(self.points)
        return calc.get_subpaths()

    def point_from_proportion(self, alpha: float):
        calc = VMobject()
        calc._set_points(self.points)
        return calc.point_from_proportion(alpha)


ParametricCurve = ParametricFunction


class FunctionGraph(ParametricFunction):
    """The graph y = function(x) across the frame by default (Manim's)."""

    def __init__(self, function: Callable, x_range=None, color=PURE_YELLOW, **kwargs):
        if x_range is None:
            r = current_theme().frame_x_radius
            x_range = (-r, r)
        self.x_range = x_range

        def parametric_function(t):
            y = function(t)
            if contains_expr((t, y)):
                return _point(t, y)
            if np.ndim(t) > 0:  # vectorized: the parameters at once
                return t, y, np.zeros_like(t, dtype=float)
            return np.array([t, y, 0])

        self.parametric_function = parametric_function
        self.underlying_function = function
        super().__init__(parametric_function, self.x_range, color=color, **kwargs)

    def get_function(self):
        return self.function

    def get_point_from_function(self, x):
        return self.parametric_function(x)


def _point(x, y):
    from palladion.mobject.values import point as make_point

    return make_point([x, y, 0.0])


class ImplicitFunction(VMobject):
    """The curve f(x, y) = 0 over a box, found once at build (Manim's, through the
    contouring Manim calls, ported in `_isoline/`)."""

    def __init__(self, func: Callable, x_range=None, y_range=None, min_depth: int = 5, max_quads: int = 1500,
                 use_smoothing: bool = True, **kwargs):
        self.function = func
        self.min_depth = min_depth
        self.max_quads = max_quads
        self.use_smoothing = use_smoothing
        theme = current_theme()
        self.x_range = x_range or [-theme.frame_width / 2, theme.frame_width / 2]
        self.y_range = y_range or [-theme.frame_height / 2, theme.frame_height / 2]
        super().__init__(**kwargs)

    def generate_points(self):
        from ._isoline import plot_isoline

        p_min = np.array([self.x_range[0], self.y_range[0]])
        p_max = np.array([self.x_range[1], self.y_range[1]])
        curves = plot_isoline(fn=lambda u: self.function(u[0], u[1]), pmin=p_min, pmax=p_max,
                              min_depth=self.min_depth, max_quads=self.max_quads)
        curves = [np.pad(curve, [(0, 0), (0, 1)]) for curve in curves if curve != []]
        for curve in curves:
            self.start_new_path(curve[0])
            self.add_points_as_corners(curve[1:])
        if self.use_smoothing:
            self.make_smooth()
        return self


__all__ = ["ParametricFunction", "ParametricCurve", "FunctionGraph", "ImplicitFunction"]
