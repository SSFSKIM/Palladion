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

**Declared gaps** apply before scaling, to both traces and samples. A trace keeps
its live formula: the engine flattens each continuous piece separately. Placement
and the reveal use the same pieces, irrespective of later edits to the input list.

**Near a pole the drawn path is clipped:** the engine cuts a plot's polyline to a box
2^8 frames wide and high about the frame's centre, through the plot's world transform,
so the box follows the camera and no pan or pull-back can show the cut. A plot whose
points must reach farther than 128 frame heights from the view's centre is drawn only
to there: give it a parameter range that stays inside, or move the view to it.

**A reveal is Manim's.** `Create`, `Write` and their kin show the part of a plot that
Manim's `pointwise_become_partial` shows, by proportion of Manim's curves (one per sample
step, counted across the pieces), through the node's trim: a traced plot's trim is a
position on its parameter range (the engine cuts the sampling it keeps there, with no
sampling per frame), a sampled one's a share of its samples, each mapped from Manim's
proportion. A plot whose range already reads a value is refused there: the value is its
reveal.

**Reads are Manim's points.** Placement, `points` and the areas built on a graph read the
control points Manim's construction gives (the function at Manim's sample parameters,
joined as corners and smoothed), computed in Python when first read and carried through
the node's transform as edits move it (`mobject/frame.py`). A function that reads a
tracker has no constant points: such a read raises, naming `axes.live.i2gp(x, graph)`,
a point that follows the tracker. For sampled curves, distance and dashes instead
use the captured straight segments; the placement grid is not their path.
"""

from __future__ import annotations

import math
from fractions import Fraction
from itertools import chain
from typing import Callable

import numpy as np

from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve
from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject import Mobject, VMobject
from palladion.mobject.frame import frame_of
from palladion.mobject.values import settled
from palladion.theme.colors import PURE_YELLOW
from palladion.theme.default import current_theme

from ._values import constant, contains_expr, varies
from .anchor import CurveAnchor
from .scale import LinearBase

DEFAULT_SAMPLES = 1024


_PLACEMENT_LIMIT = 2 ** 22  # points of Manim's placement grid computed at construction at most


class _ZRefused(NotImplementedError):
    """A curve with a z: the refusal is its own, not a callback's NotImplementedError."""


def _z_refused(name: str) -> _ZRefused:
    return _ZRefused(f"{name}: a curve that leaves the plane (its z is not 0) is a P.Curve3D(function, t_range=...), or ax.plot_parametric_curve of a P.ThreeDAxes")


def _planar(p, name: str) -> tuple:
    """A point's x and y: a missing z is 0, and a z that is not the number 0 is refused
    (the engine draws 2D curves), on every path alike."""
    seq = list(p) if not isinstance(p, Expr) else [p]
    if len(seq) == 3:
        z = constant(settled(seq[2]))
        if z is None or z != 0:
            raise _z_refused(name)
        seq = seq[:2]
    return tuple(seq)


def _flat(points) -> bool:
    """Whether `points` (a `_held` result) is an (n, 3) float array of points on the plane
    (every z the number 0: `_planar`'s test, which a z of NaN fails), whose x and y are
    then the rows `_planar` would give."""
    return (type(points) is np.ndarray and points.dtype == np.float64 and points.ndim == 2 and points.shape[1] == 3
            and not np.any(points[:, 2] != 0))


_FLAT_KINDS = frozenset((float, int, np.float64, np.int64, Expr))  # what a point of a curve is mostly made of


def _sampled(function):
    """`ts -> points`, `function` called once a parameter, in order: an (n, 3) float array where every point is numbers
    and constant expressions, evaluated together; else each as `ParametricFunction` keeps it."""
    def points(ts):
        made = []
        for t in ts:
            p = function(t)
            if type(p) in (tuple, list) and _FLAT_KINDS.issuperset(map(type, p)):
                p = tuple(p)  # now: a function may fill one list and return it each time
            elif not contains_expr(p):
                p = np.asarray(p)
            made.append(p)
        if made and all([isinstance(p, np.ndarray) and p.dtype == np.float64 and p.shape == (3,) for p in made]):
            return np.array(made)
        width = len(made[0]) if made and type(made[0]) is tuple else 0
        if width in (2, 3) and all([type(p) is tuple and len(p) == width for p in made]):
            rows = X._numbers(list(chain.from_iterable(made)))
            if rows is not None:
                rows = np.array(rows).reshape(-1, width)
                return rows if width == 3 else np.column_stack([rows, np.zeros(len(rows))])
        return [p if contains_expr(p) else np.asarray(p) for p in made]

    return points


def _planar_rows(out, n: int, name: str):
    """A vectorized function's x and y rows over n parameters, its z as `_planar`'s."""
    rows = list(out)
    if len(rows) == 3:
        z = rows[2]
        if varies(z) or np.any(np.asarray(z, dtype=float) != 0):
            raise _z_refused(name)
    return np.broadcast_to(rows[0], (n,)), np.broadcast_to(rows[1], (n,))


def _reads_varying(node) -> bool:
    """Whether a traced curve reads a value that varies (a tracker, time)."""
    from palladion.ir.schema_fb import ExprOp as Op

    if not isinstance(node, CoreCurve):
        return False  # a sampled curve holds numbers
    return any(isinstance(c, Expr) and any(leaf.op in (Op.Read, Op.Time) for leaf in X.leaves(c))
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


def _clamped(a):
    """A proportion held to [0, 1], as Manim's `pointwise_become_partial` clips one."""
    return X.minimum(X.maximum(a, 0.0), 1.0) if isinstance(a, Expr) else min(max(float(a), 0.0), 1.0)


def _piecewise(knots: list, a):
    """The value at `a` of the function linear between `knots` (`(a, v)` pairs, `a`
    rising; two at one `a` a step there, its right value taken from that `a` on): an
    expression of `a`, each end exact (`v0 (1 - w) + v1 w`)."""
    segs = [(a0, v0, a1, v1) for (a0, v0), (a1, v1) in zip(knots, knots[1:]) if a1 > a0]

    def on(seg):
        a0, v0, a1, v1 = seg
        w = (a - a0) / (a1 - a0)
        return v0 * (1.0 - w) + v1 * w

    out = on(segs[-1])
    for seg in reversed(segs[:-1]):
        out = X.where(a < seg[2], on(seg), out) if isinstance(a, Expr) else (on(seg) if a < seg[2] else out)
    return out


_ARANGE_MADE = 1 << 16  # at most this many samples are made to read np.arange's last one


def _arange_count(t1, t2, step) -> tuple[int, float]:
    """The length of `np.arange(t1, t2, step)` and its last value (`t1` when empty), as
    NumPy gives them, without making the samples where there are many. The ends and step
    stay in their own arithmetic (a float32 range counts in float32, as NumPy's does):
    NumPy's length is `ceil((t2 - t1) / step)` in it (one where that quotient is a
    positive zero of a nonzero span), and its i-th value `t1 + i * d` with
    `d = (t1 + step) - t1` in its result type, which NumPy's fill may fuse into one
    rounding: the last of a short range is read from NumPy itself, and of a long one
    computed in exact arithmetic and rounded once (the fused form)."""
    q = (t2 - t1) / step
    if q == 0 and t2 != t1:
        n = 0 if math.copysign(1.0, float(q)) < 0 else 1
    else:
        n = max(0, math.ceil(q)) if math.isfinite(q) else 0
    if n == 0:
        return 0, float(t1)
    if n <= _ARANGE_MADE:
        return n, float(np.arange(t1, t2, step)[-1])
    kind = np.result_type(t1, t2, step).type
    d = (kind(t1) + kind(step)) - kind(t1)
    return n, float(kind(float(Fraction(n - 1) * Fraction(float(d)) + Fraction(float(t1)))))

def _sample_share(pieces: list, t: float) -> float:
    """The proportion of a sampled plot's segments (n - 1 a piece, each piece uniform in
    its range) that ends at parameter `t`."""
    for j, (t1, t2) in enumerate(pieces):
        if min(t1, t2) <= t <= max(t1, t2):
            w = 0.0 if t2 == t1 else (t - t1) / (t2 - t1)
            return (j + w) / len(pieces)
    raise ValueError(f"{t} lies in no piece of the plot")


class _PathCapture:
    """Trace or record data before axes map them, during the drawing's own
    evaluation. In particular a signed polar radius cannot be recovered from
    the scene point. Placement's later evaluations do not revise the data."""

    def __init__(self, axes, function, polar):
        self.axes, self.function, self.polar = axes, function, polar
        self.rows = []

    def __call__(self, t):
        def data(x):
            raw = self.function(x)
            return (raw,) if self.polar else tuple(raw)

        if self.rows is not None and isinstance(t, Expr) and t.has_param:
            self.formula = tuple(map(X.lift, data(X.param())))
            values = X.substitute(self.formula, {0: t})
        else:
            values = data(t)
            if self.rows is not None:
                if np.ndim(t):
                    self.rows.extend(np.column_stack([np.broadcast_to(c, np.shape(t)) for c in values]))
                else:
                    self.rows.append(values)
        if self.polar:
            return self.axes.pr2pt(values[0], t)
        return self.axes.coords_to_point(*values[:self.axes.dimension])

    def finish(self, node):
        data = self.formula if isinstance(node, CoreCurve) else np.asarray(self.rows, dtype=float)
        self.rows = None
        return data


class ParametricFunction(Mobject):
    """A parametric curve `function(t) -> (x, y, z)` over `t_range` (Manim's)."""

    _VECTOR = True
    _BOUNDARY_ANCHORS = True  # placement reduces the anchors, as for a VMobject

    def __init__(self, function: Callable, t_range=(0, 1), scaling=LinearBase(), dt: float = 1e-8,
                 discontinuities=None, use_smoothing: bool = True, use_vectorized: bool = False, *,
                 samples: int | None = None, key: str | None = None, _held=None, _pieces=None, **style):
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
        # The pieces, fixed now (`_boundary_times`). A range whose end varies takes no
        # discontinuities (`_curve_node` refuses them), so its pieces are its ends.
        # `_pieces`: the parameter spans, ascending, to sample instead of the whole range (a
        # sampled plot's derivative, which has no data in its source's gaps: `graphing.py`).
        self._times = (self.t_min, self.t_max)
        self._has_cuts = False
        if (_pieces is not None or discontinuities is not None) and not self._ranged():
            times = self._piece_times(_pieces)
            self._has_cuts = _pieces is not None or times != self._times
            self._times = times
            self.t_min, self.t_max = times[0], times[-1]
        # `_held(ts)`: the function at each of many parameters at once, rows bit for bit
        # `self.function`'s, for the samples taken while the curve is made (a plot's, its
        # axes read once: `graphing.py` `_plot`). Not kept: a later call reads the axes anew.
        held = None if use_vectorized else _held or _sampled(function)
        node = self._curve_node(samples, key, held)
        if isinstance(function, _PathCapture):
            self._path_data = function.finish(node)
            self._polar = function.polar
        self._reads_varying = self._ranged() or _reads_varying(node)
        # What placement reads, fixed now: a function that reads another handle (a plot's
        # axes, through c2p) gives the points it gives at construction, as in Manim. A
        # failure of that grid (a range too long for its step, a function that fails where
        # the drawn samples do not fall) is kept and raised by the first read that needs it.
        try:
            self._manim_points = self._generate_points(held)
        except Exception as e:  # noqa: BLE001 -- raised afresh at each read that needs it
            self._manim_points = _Deferred(e)
        super().__init__(node)
        self._init_style(**style)

    def _init_style(self, fill_color=None, fill_opacity=None, stroke_color=None, stroke_opacity=None,
                    stroke_width=None, *, color=None, cap_style=None, joint_type=None, z_index=0, blend: str = "normal",
                    brightness=1, shadow=None, glow=None) -> None:
        """VMobject's keywords and defaults (the current theme's paint)."""
        theme = current_theme()
        self.set_color(theme.color if color is None else color, family=False)
        self.set_fill(fill_color, theme.filled(fill_color) if fill_opacity is None else fill_opacity, family=False)
        self.set_stroke(stroke_color, theme.stroke_width if stroke_width is None else stroke_width,
                        theme.stroke_opacity if stroke_opacity is None else stroke_opacity, family=False)
        self._init_stroke_form(cap_style, joint_type)
        if z_index:
            self.z_index = z_index
        self._first_effects(shadow, glow, blend, brightness)

    # -- the node ------------------------------------------------------------------------
    def _boundary_times(self) -> list:
        """Manim's pieces: the range, less `dt` either side of each discontinuity in it, in
        the direction the range is given. Taken when the curve is made, as its samples are:
        every read of the pieces (the samples, the reveal, a strip's heights) is of the pieces
        sampled, whatever the list of discontinuities given (held, not copied) holds since."""
        return list(self._times)

    def _piece_times(self, spans=None) -> tuple:
        """Subtract the union of the open holes from the source spans.

        Work in ascending parameter order, before scaling. A hole meeting
        an end shortens the domain. Overlapping or touching holes cannot
        create a drawable island. Preserve the original direction at exit.
        """
        lo, hi = sorted((self.t_min, self.t_max))
        if spans is None:
            spans = [(lo, hi)]
        breaks = () if self.discontinuities is None else self.discontinuities
        holes = []
        for t in sorted(set(map(float, breaks))):
            if not math.isfinite(t):
                raise ValueError("discontinuities must be finite parameter values")
            if not lo <= t <= hi:
                continue
            if not math.isfinite(self.dt) or self.dt <= 0:
                raise ValueError("discontinuities need a finite positive dt; set dt or drop the cuts")
            a, b = t - self.dt, t + self.dt
            if not a < t < b:
                raise ValueError(f"discontinuity at {t}: widen the hole with a larger dt or drop the cut")
            if holes and a <= holes[-1][1]:
                holes[-1] = (holes[-1][0], b)
            else:
                holes.append((a, b))

        times = []
        for start, end in spans:
            if not holes:
                times.extend((start, end))
                continue
            for a, b in holes:
                if a >= end:
                    break
                if b <= start:
                    continue
                if start < a:
                    times.extend((start, a))
                start = b
            if start < end:
                times.extend((start, end))
        if not times:
            raise ValueError("discontinuities leave no drawable piece; reduce dt or drop a cut")
        return tuple(times if self.t_min <= self.t_max else reversed(times))

    def _ranged(self) -> bool:
        """Whether an end of the range varies (a tracker's value: the reveal)."""
        return varies((self.t_min, self.t_max))

    def _curve_node(self, samples, key, held=None):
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
            cuts = self._times[1:-1]
            if cuts and self.t_min > self.t_max:
                cuts = cuts[::-1]
            try:
                return CoreCurve(lambda u: _planar(self.function(scale(u)), name), (self.t_min, self.t_max), key=key,
                                 type_name=name, cuts=cuts, **stroke)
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
                points = held([float(scale(t)) for t in ts])
                if _flat(points):
                    rows.extend(zip(points[:, 0].tolist(), points[:, 1].tolist(), strict=True))
                    continue
            for p in points:
                if varies(p):
                    reason = (f"samples={n} requests fixed points" if samples is not None else
                              "the function could not be traced and fell back to fixed points")
                    remedy = "omit samples= and " if samples is not None else ""
                    raise TypeError(f"{name}: {reason}, but the curve reads a changing value; "
                                    f"{remedy}use traceable arithmetic (e.g. numpy.cos instead of math.cos)")
                x, y = _planar(p, name)
                rows.append((float(x), float(y)))
        return SampledCurve(lambda i: rows[int(i)], (0, len(rows) - 1), len(rows), key=key, type_name=name,
                            **stroke)

    def _settle_form(self, compiler) -> None:
        """Settles nothing: says of a filled curve the engine would fill in pieces."""
        if isinstance(self.node, CoreCurve):
            from ._area_edge import check_fill

            check_fill(self, compiler)

    # -- the reveal (C3 AD8; the kernel's `_reveal`, V5's reveals) -------------------------
    def _has_own_points(self) -> bool:
        """A plot draws its curve whatever its points read (a value that varies leaves no
        numbers in Python, but the curve is drawn)."""
        return True

    def _manim_curve_knots(self) -> list[tuple[float, float]]:
        """Where the parameter lies against the proportion of Manim's curves, which is what
        `Create` reveals (`pointwise_become_partial`, counted across the pieces): `(a, t)`
        pairs, `a` rising from 0 to 1, between which `t` is linear in `a`. Manim samples each
        piece at `np.arange(t1, t2, step)` and its end, one curve between two samples, so
        within a piece the curves are equal steps but the last, which ends at the piece's
        end; two pairs at one `a` are a break (the parameter leaps across `2 dt`)."""
        times = self._boundary_times()
        pieces = []
        for t1, t2 in zip(times[0::2], times[1::2], strict=True):
            step = abs(self.t_step) if t2 >= t1 else -abs(self.t_step)
            n, last = _arange_count(t1, t2, step)  # one curve from each sample, in the range's own arithmetic
            # arange can overshoot by rounding. Keep the curve count but
            # pin that last step to its piece, as in the placement grid.
            low, high = sorted((float(t1), float(t2)))
            pieces.append((float(t1), float(t2), min(max(last, low), high), n))
        total = sum(n for *_, n in pieces)
        if total == 0:  # a range of no length: no curve to count
            return [(0.0, float(times[0])), (1.0, float(times[-1]))]
        knots, c = [], 0
        for t1, t2, last, n in pieces:
            if n == 0:
                continue
            knots.append((c / total, t1))
            if n > 1:
                knots.append(((c + n - 1) / total, last))
            c += n
            knots.append((c / total, t2))
        return knots

    def _reveal(self, start, end) -> list:
        """The part of the plot between two proportions (`Mobject._reveal`), by proportion of
        Manim's curves as Manim's `Create` shows it: its node's trim (in Proportion mode, as a
        path's reveal), each proportion mapped to where Manim's curves end
        (`_manim_curve_knots`). A traced plot's trim is a position on its parameter range
        (package.fbs TrimMode: 0 and 1 its authored ends), a sampled one's a share of its
        samples. Nothing is written to the plot, and asked again the answer is the same."""
        from palladion.ir import schema_fb as fb
        from palladion.timeline.animation import Change

        if getattr(self, "_windowed", False):
            # Parameterized over the visible interval, so a trim already measures
            # the proportion drawn, even while the window changes.
            return [Change(self.node, prop, lambda p, cur, f=f: (_clamped(f(p)),))
                    for prop, f in (("trim_start", start), ("trim_end", end)) if f is not None]
        if self._ranged():
            raise NotImplementedError(
                f"a reveal of {self!r}: its range reads a value that varies, which already shows the part of the "
                "plot it reaches; animate the value instead (`tracker.animate.set_value(...)`), or create a plot "
                "over a range of numbers")
        node = self.node
        knots = self._manim_curve_knots()
        if node.trim_mode != fb.TrimMode.Proportion:  # the reveal writes positions into the trim
            if isinstance(node, SampledCurve):
                raise NotImplementedError(
                    f"a reveal of {self!r}, whose trim is measured in ArcLength mode: Manim reveals a plot by its "
                    "proportion of curves, which that trim does not measure; reveal it with the node's trim in "
                    "Proportion mode, or animate trim_start and trim_end")
            raise NotImplementedError(
                f"a reveal of {self!r}, whose trim mode is ArcLength: a plot is revealed by a share of its parameter "
                "range (Manim's proportion of curves), which an arc-length trim does not measure; leave the trim mode "
                "at its default")
        if isinstance(node, SampledCurve):
            times = self._boundary_times()
            pieces = list(zip(times[0::2], times[1::2], strict=True))
            shares = [(a, _sample_share(pieces, t)) for a, t in knots]
        else:
            lo, hi = node.t_range
            # In drawing order, a gap's first edge belongs to the preceding
            # piece (round toward 0), its second to the next (toward 1).
            inward = {float(t): i % 2 for i, t in enumerate(self._times[1:-1])}

            def position(a: float, t: float) -> float:
                """The trim's position at parameter t: the range's own ends are 0 and 1, stated, not
                computed; a range of one parameter has every position, so the proportion is its own."""
                if lo == hi:
                    return a
                if t == lo or t == hi:
                    return 0.0 if t == lo else 1.0
                share = (t - lo) / (hi - lo)
                if t in inward:
                    # Invert curve_param (path_ops.cpp) in binary64. Even a
                    # one-ulp miss into the hole puts the tip on the old piece.
                    toward = inward[t]
                    increasing = (hi > lo) == bool(toward)
                    while share != toward:
                        got = lo if share <= 0 else hi if share >= 1 else lo + share * (hi - lo)
                        if not (got < t if increasing else got > t):
                            break
                        share = math.nextafter(share, toward)
                return share

            shares = [(a, position(a, float(t))) for a, t in knots]
        ends = (("trim_start", start), ("trim_end", end))
        return [Change(node, prop, lambda p, cur, f=f: (_piecewise(shares, _clamped(f(p))),))
                for prop, f in ends if f is not None]

    def at_fraction(self, fraction) -> CurveAnchor:
        """Live scene-space point and tangent at a fraction of the parameter range.

        Fractions clamp to [0, 1] and follow the range if its ends move. This
        is not arc length. The curve must be traced and on the scene; the
        function must be defined at the queried parameter. Inside a declared gap
        a fixed query is refused and a live query yields nonfinite coordinates.
        """
        if not isinstance(self.node, CoreCurve):
            raise NotImplementedError("at_fraction requires a traced curve: use expression arithmetic "
                                      "in the function and omit samples=")
        return CurveAnchor(self.node, X.lift(fraction))

    @property
    def reveal_tip(self) -> CurveAnchor:
        """The analytic endpoint at the live end trim, e.g. during Create.

        In a declared gap the tip stays at the preceding endpoint in drawing
        order. Does not seek the last pixel across a pole, dash, clip, warp or occlusion.
        """
        from palladion.ir import schema_fb as fb

        if self.node.trim_mode != fb.TrimMode.Proportion:
            raise NotImplementedError("reveal_tip needs parameter trim, not arc length; "
                                      "use at_fraction for an explicit parameter position")
        # A reversed trim collapses onto its start (package.fbs TrimMode).
        end = X.maximum(self.node.read("trim_start"), self.node.read("trim_end"))
        if isinstance(self.node, CoreCurve) and self.node.cuts:
            return CurveAnchor(self.node, end, _tip=True)
        return self.at_fraction(end)

    # -- Manim's names ---------------------------------------------------------------------
    def get_function(self):
        return self.function

    def get_point_from_function(self, t):
        if hasattr(self, "_plotted_on") or isinstance(self, FunctionGraph):
            from .graphing import _PlotReader

            return _PlotReader(self).point(t)
        return self.function(t)

    # -- reads: Manim's control points -----------------------------------------------------
    def _generate_points(self, held=None):
        """Manim's `generate_points`, in the node's coordinates (where the curve is when
        made); a string saying why there are none where the function or the range reads
        a value that varies."""
        varying = (f"{type(self).__name__}: its function or its range reads a value that varies, so its points "
                   "are not numbers in Python: read a point of it as axes.live.i2gp(x, graph), which follows the value")
        if self._reads_varying:
            return varying
        name = type(self).__name__
        pieces, slices, offset = [], [], 0
        times = self._boundary_times()
        count = sum(abs(t2 - t1) for t1, t2 in zip(times[0::2], times[1::2], strict=True)) / abs(self.t_step)
        if not count <= _PLACEMENT_LIMIT:
            raise ValueError(f"{name}: Manim's placement points are the function at every step of {self.t_step} "
                             f"over the range, {count:.3g} of them: give the range a larger step to read placement")
        for t1, t2 in zip(times[0::2], times[1::2], strict=True):
            step = abs(self.t_step) if t2 >= t1 else -abs(self.t_step)  # along the range's direction
            grid = np.clip(np.arange(t1, t2, step), min(t1, t2), max(t1, t2))
            t_range = np.array([*self.scaling.function(grid), self.scaling.function(t2)])
            if self.use_vectorized:
                out = self.function(t_range)
                if varies(out):
                    return varying
                x, y = _planar_rows(out, len(t_range), name)
                points = np.stack([x, y, np.zeros(len(t_range))], axis=1).astype(float)
            else:
                values = held(t_range)
                if _flat(values):
                    points = np.column_stack([values[:, 0], values[:, 1], np.zeros(len(t_range))])
                elif any(varies(p) for p in values):
                    return varying
                else:
                    points = np.array([(*_planar(p, name), 0.0) for p in values], dtype=float)
            # Geometry proximity is not connectivity. Smooth each run alone
            # even if its endpoints are within the path join tolerance.
            calc = VMobject()
            calc.start_new_path(points[0])
            calc.add_points_as_corners(points[1:])
            if self.use_smoothing:
                calc.make_smooth()
            piece = np.array(calc.points, dtype=float)
            pieces.append(piece)
            slices.append(slice(offset, offset + len(piece)))
            offset += len(piece)
        self._piece_slices = tuple(slices)
        return pieces[0] if len(pieces) == 1 else np.concatenate(pieces)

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
        points = self.points
        calc = VMobject()
        return [path for piece in self._piece_slices for path in calc.get_subpaths_from_points(points[piece])]

    def _plot_data(self):
        """A script-line dataset read: no placement needed, but no morph either."""
        return self

    def _plot_pose(self):
        """The placed drawing at the script line (a points read in plain_reads).
        A Transform can leave a known box but no equation or samples to read."""
        return self

    def _sample_runs(self):
        """(start, end, row slice) per piece, in drawing order, excluding pen lifts."""
        times = self._times
        count = len(times) // 2
        stride, remainder = divmod(len(self.node.values) + 1, count)
        if remainder or stride < 3:
            raise NotImplementedError("The sampled curve's rows no longer match its pieces: plot it again")
        return [(a, b, slice(i * stride, (i+1) * stride - 1))
                for i, (a, b) in enumerate(zip(times[::2], times[1::2], strict=True))]

    def _sample_curves(self, rows):
        pieces = [VMobject().set_points_as_corners(rows[span]).points for _, _, span in self._sample_runs()]
        return np.concatenate(pieces), tuple(np.cumsum([len(piece) for piece in pieces[:-1]]))

    def _drawn_path(self):
        """The path for distance and dashes. Sampled ink consists of straight
        segments, independent of the step and smoothing of the placement grid."""
        if not isinstance(self.node, SampledCurve):
            points = self.points
            breaks = tuple(piece.start for piece in self._piece_slices[1:])
        else:
            from .graphing import _placed_points

            if "_vs" in self.__dict__:
                raise NotImplementedError("DashedVMobject: dash the sampled path before animating it, "
                                          "not its live view")
            points, breaks = self._sample_curves(_placed_points(self._plot_pose(), self.node.values))
        return VMobject()._set_points(points, breaks=breaks)

    def point_from_proportion(self, alpha: float):
        if isinstance(self.node, SampledCurve) and "_vs" in self.__dict__:
            from palladion.mobject.proportion import point_at

            from .graphing import _PlotReader

            if (a := constant(alpha)) is not None and not 0 <= a <= 1:
                raise ValueError(f"Alpha {alpha} not between 0 and 1.")
            reader = _PlotReader(self)
            curves, _ = self._sample_curves(np.column_stack((self.node.values, np.zeros(len(self.node.values)))))
            # A stretch reweights the chords. Measure their world vectors,
            # never the jumps from a pen lift to the next piece.
            lengths = []
            for delta in curves[3::4] - curves[::4]:
                u, v, _ = reader.world(*delta[:2], direction=True)
                lengths.append(X.sqrt(u*u + v*v))
            x, y, _ = point_at(curves, alpha, lengths)
            return reader.world(x, y)
        return self._drawn_path().point_from_proportion(alpha)


ParametricCurve = ParametricFunction


class _GraphFormula:
    """Save the source expression during the curve's single parameter trace.

    A derivative graph needs dy/dx before axis scaling and range mapping.
    Reinvoking the Python closure later could give a different function.
    """

    def __init__(self, function):
        self.function = function
        self.expression = None

    def __call__(self, x):
        if not isinstance(x, Expr) or not x.has_param:
            return self.function(x)
        if self.expression is None:
            self.expression = X.lift(self.function(X.param()))
        y, = X.substitute((self.expression,), {0: x})
        return y


class FunctionGraph(ParametricFunction):
    """The graph y = function(x) across the frame by default (Manim's)."""

    def __init__(self, function: Callable, x_range=None, color=PURE_YELLOW, **kwargs):
        if x_range is None:
            r = current_theme().frame_x_radius
            x_range = (-r, r)
        self.x_range = x_range
        formula = _GraphFormula(function)

        def parametric_function(t):
            y = formula(t)
            if contains_expr((t, y)):
                return _point(t, y)
            if np.ndim(t) > 0:  # vectorized: the parameters at once
                return t, y, np.zeros_like(t, dtype=float)
            return np.array([t, y, 0])

        self.parametric_function = parametric_function
        self.underlying_function = function
        super().__init__(parametric_function, self.x_range, color=color, **kwargs)
        self._formula = formula.expression if isinstance(self.node, CoreCurve) else None

    def get_function(self):
        return self.function

    def get_point_from_function(self, x):
        return super().get_point_from_function(x)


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
