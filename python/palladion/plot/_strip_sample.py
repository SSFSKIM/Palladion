"""A sampled plot's ordinate at an abscissa, read from the samples it captured.

A plot that `axes.plot` sampled (`samples=n`, or a function that does not trace) holds
its samples as scene points in its node (`SampledCurve.values`: `c2p(x, f(x))` with the
axes where they were at the plot, a non-finite row between the pieces a discontinuity
splits), and the renderer joins each two consecutive rows of a piece with a straight
segment (`cpp/eval/src/scene.cpp`, `PolylineWriter`). The author's function is never called
again: a closure edited since would give another curve than the one drawn.

The axes' map is affine in each axis's own units (its scaling's inverse of a coordinate:
a log axis's exponent), so a straight scene segment is straight in those units. The
ordinate at `x` is the interpolation, in the axes' units, of the two samples about `x`,
read back through the y axis's scaling: where the plot is drawn on its axes, whatever
moved both since. The samples' y units are recovered through the three points the plot
recorded of its axes (`graphing.py` `_probe`). A `FunctionGraph` made on its own has no
axes: its samples `(x, f(x))` are its data, as its function's are (Manim reads its
`underlying_function`), and straight in them.

A piece holds `x` by its plotted ends (`scaling(t)` at its first and last parameter, the
numbers a strip's range is clipped to, `graphing.py` `_plotted_ends`), not by the units
`x` maps back to: the round trip need not land on the end (`log10(1000.)` is
`2.9999999999999996`). Inside a piece the units are clamped to it, so a gap between pieces
holds nothing and an end reads its sample.
"""

from __future__ import annotations

import math
from functools import cache

import numpy as np

from palladion import expr as X
from palladion.core import SampledCurve
from palladion.expr import Expr

from ._values import constant
from .scale import LinearBase

__all__ = ["sampler", "chord", "spans", "reads_samples", "OutsideSamples"]


class OutsideSamples(ValueError):
    """No sampled piece covers this input."""


def reads_samples(graph) -> bool:
    """Whether `sampler` reads `graph` (a strip's height): a sampled plot, or a sampled
    `FunctionGraph` made on its own. A bare `ParametricFunction` has no data but its points."""
    from .functions import FunctionGraph

    return (isinstance(getattr(graph, "node", None), SampledCurve)
            and not hasattr(graph, "_path_data")
            and (getattr(graph, "_plotted_on", None) is not None or isinstance(graph, FunctionGraph)))


def sampler(graph):
    """`x -> ordinate` of sampled plot `graph`, in data coordinates, as drawn: a float for
    a number `x`, an expression for one that varies (NaN outside the plot's pieces). The
    samples are read back once, here, so a partition makes one sampler for all its cells.
    The data are those of the axes `graph` was plotted on (Manim's strips read a plot's
    own function, whichever axes draw them), or a standalone `FunctionGraph`'s own.

    Raises NotImplementedError here for a graph whose samples have no data coordinates,
    and the callable raises ValueError for a number `x` outside the sampled pieces
    (beyond the range, or inside a declared discontinuity's gap)."""
    pieces, sx, sy = _pieces(graph)
    return _interpolator(pieces, sx, sy, _spacing(graph))


def path_samples(graph):
    """Read a sampled path at a parameter, not a Cartesian x. Interpolate the
    components in axis units so the point stays on the drawn chord, even on a
    log axis. Polar coordinates additionally retain the signed radius samples."""
    axes = graph._plotted_on[0]
    sx, sy = axes.x_axis.scaling, axes.y_axis.scaling
    scales = [sx, sy] + [LinearBase()] * (1 if graph._polar else graph._path_data.shape[1] - 2)
    pieces = [[] for _ in scales]
    offset = 0
    for a, b, span in graph._sample_runs():
        n = span.stop - span.start
        ts = np.linspace(a, b, n)
        rows = graph._path_data[offset:offset+n]
        offset += n
        if a > b:
            ts, rows = ts[::-1], rows[::-1]
        ends = sorted(float(graph.scaling.function(t)) for t in (a, b))
        if graph._polar:
            theta = graph.scaling.function(ts)
            r = rows[:, 0]
            rows = np.column_stack((r*np.cos(theta), r*np.sin(theta), r))
        for col, scale, held in zip(rows.T, scales, pieces, strict=True):
            held.append((ts, scale.inverse_function(col), *ends))
    return tuple(_interpolator(held, graph.scaling, scale) for held, scale in zip(pieces, scales, strict=True))


def _interpolator(pieces, sx, sy, spacing=None):
    @cache
    def tables():
        def table(t, vs):
            if t[0] == t[-1]:
                return float(vs[0])
            if spacing is not None:
                return X.SampledTable(0, len(t) - 1, np.column_stack((t, vs)))
            return X.SampledTable(t[0], t[-1], vs)

        return [(lo, hi, table(t, vs)) for t, vs, lo, hi in pieces]

    def at(x):
        if isinstance(x, np.ndarray) and x.ndim:
            # Trapezoid grid inside one continuous piece. Only scale in
            # bulk on linear axes, where the conversions are elementwise.
            if type(sx) is LinearBase and type(sy) is LinearBase:
                for ts, vs, lo, hi in pieces:
                    if np.all((x >= lo) & (x <= hi)):
                        u = np.clip(sx.inverse_function(x), ts[0], ts[-1])
                        k = np.clip(np.searchsorted(ts, u, side="right") - 1, 0, len(ts) - 2)
                        with np.errstate(all="ignore"):
                            w = (u - ts[k]) / (ts[k + 1] - ts[k])
                            v = vs[k] + w * (vs[k + 1] - vs[k])
                        v = np.where(u == ts[k], vs[k], np.where(u == ts[k + 1], vs[k + 1], v))
                        return sy.function(v)
            return np.asarray([at(v) for v in x.flat]).reshape(x.shape)
        if isinstance(x, Expr):
            c = constant(x)
            if c is None:
                return sy.function(_moving(tables(), x, sx.inverse_function(x), spacing))
            x = c
        return float(sy.function(_fixed(pieces, sx, float(x))))

    return at


def chord(graph):
    """`x -> (run, rise)` of sampled plot `graph` at data x: the drawn segment that holds
    `x`, between its two samples in data coordinates (the right one at an interior sample,
    the inward one at a piece's end). Floats for a number `x`, expressions for one that
    varies (NaN outside the pieces), the same numbers either way. It is the tangent of what
    is drawn whatever the scale of x: no difference step to round away, or to reach across
    a gap. Raises as `sampler` does."""
    pieces, sx, sy = _pieces(graph)
    spacing = _spacing(graph)
    uniform = (sx if getattr(graph, "_plotted_on", None) is not None else spacing or sx).inverse_function
    segs = []
    for ts, vs, lo, hi in pieces:
        xs = np.array([float(sx.function(t)) for t in ts])
        ys = np.array([float(sy.function(v)) for v in vs])
        # Both searches need increasing data x, not increasing axis units.
        if xs[0] > xs[-1]:
            xs, ys = xs[::-1], ys[::-1]
        segs.append((xs, ys, lo, hi))

    def at(x):
        if isinstance(x, Expr):
            c = constant(x)
            if c is None:
                return _moving_chord(segs, x, uniform)
            x = c
        x = float(x)
        for xs, ys, lo, hi in segs:
            if lo <= x <= hi:
                k = min(max(int(np.searchsorted(xs, x, side="right")) - 1, 0), len(xs) - 2)
                return float(xs[k + 1] - xs[k]), float(ys[k + 1] - ys[k])
        raise _outside(pieces, x)

    return at


def spans(graph) -> list:
    """The data x of sampled plot `graph`'s pieces, `(lo, hi)` each, ascending."""
    return [(lo, hi) for *_, lo, hi in _pieces(graph)[0]]


def _spacing(graph):
    """A standalone graph's scaling, where its samples are uniform in it and not in x."""
    standalone = getattr(graph, "_plotted_on", None) is None
    return graph.scaling if standalone and type(graph.scaling) is not LinearBase else None


def _pieces(graph):
    """`(pieces, x scaling, y scaling)`: per sampled piece `(ts, vs, lo, hi)`, its samples
    in the units (ascending in t), and its plotted ends in data x, lo <= hi."""
    name = type(graph).__name__
    if getattr(graph, "_formula", None) is not None:
        raise NotImplementedError(f"{name} is traced, not sampled: read its captured formula (graph._formula) "
                                  "at x, as the strips of a traced plot do")
    if not isinstance(getattr(graph, "node", None), SampledCurve):
        raise NotImplementedError(f"{name} is not a sampled curve: give a plot that axes.plot sampled "
                                  "(samples=n, or a function that does not trace)")
    if not reads_samples(graph):
        raise NotImplementedError(f"{name} was not made by axes.plot, so its samples have no data coordinates: "
                                  "plot it with axes.plot(fn, x_range, samples=n)")
    rows = np.asarray(graph.node.values, dtype=np.float64)
    plotted = getattr(graph, "_plotted_on", None)
    if plotted is None:  # a standalone FunctionGraph: its rows are its data
        sx = sy = LinearBase()
        us_all, vs_all = rows[:, 0], rows[:, 1]
    else:
        sx, sy, us_all, vs_all = _plotted_units(graph, name, plotted, rows)
    pieces = []
    for t1, t2, rows_j in graph._sample_runs():
        n = rows_j.stop - rows_j.start
        # the parameters the plot sampled (`functions.py` `_curve_node`), or a standalone graph's own x
        ts = np.linspace(t1, t2, n) if us_all is None else us_all[rows_j]
        vs = vs_all[rows_j]
        if not np.isfinite(vs).all():  # a plot refuses a sample that is not finite (its z is NaN); a guard
            raise NotImplementedError(f"{name}: a sample is not finite, so its piece is not one drawn line: "
                                      "plot it with a discontinuity there")
        if ts[0] > ts[-1]:
            ts, vs = ts[::-1], vs[::-1]
        if np.any(np.diff(ts) < 0) or not np.isfinite(ts).all():
            raise NotImplementedError(f"{name}: its samples' x do not rise along a piece, so no one height stands "
                                      "at an x: plot it on axes, with axes.plot(fn, x_range, samples=n)")
        ends = (float(sx.function(ts[0])), float(sx.function(ts[-1])))
        pieces.append((ts, vs, min(ends), max(ends)))
    return pieces, sx, sy


def _plotted_units(graph, name, plotted, rows):
    """A plot's x and y scalings, and its rows' y in the y axis's units (x is the
    parameters sampled: None), read back through the three points its axes were at."""
    plot_axes, probe = plotted
    held = None if probe is None else [[constant(v) for v in p[:2]] for p in probe[1]]
    if held is None or any(v is None for p in held for v in p):
        raise NotImplementedError(f"{name}: its axes had no fixed point at their ranges' ends when it was plotted, "
                                  "so its samples cannot be read back as data: plot it on axes placed by numbers")
    sx, sy = plot_axes.get_x_axis().scaling, plot_axes.get_y_axis().scaling
    coords = probe[0]
    p0, p1, p2 = (np.array(p, dtype=np.float64) for p in held)
    try:
        inv = np.linalg.inv(np.column_stack((p1 - p0, p2 - p0)))
    except np.linalg.LinAlgError:
        raise NotImplementedError(f"{name}: its axes were flat when it was plotted (no area between them), so "
                                  "its samples' y cannot be read back: plot it on axes with extent") from None
    v0, v1 = sy.inverse_function(coords[0][1]), sy.inverse_function(coords[2][1])
    with np.errstate(invalid="ignore", over="ignore"):
        beta = (inv @ (rows - p0).T)[1]
        vs_all = v0 + beta * (v1 - v0)
    return sx, sy, None, vs_all


def _fixed(pieces, sx, x: float) -> float:
    """The y units at data x `x`: the piece whose plotted ends hold it, read at `x`'s
    units clamped to the piece."""
    for ts, vs, lo, hi in pieces:
        if not lo <= x <= hi:
            continue
        u = min(max(float(sx.inverse_function(x)), float(ts[0])), float(ts[-1]))
        k = min(max(int(np.searchsorted(ts, u, side="right")) - 1, 0), len(ts) - 2)
        if u == ts[k] or u == ts[k + 1]:  # a sample itself, exactly
            return float(vs[k] if u == ts[k] else vs[k + 1])
        w = (u - ts[k]) / (ts[k + 1] - ts[k])
        return float(vs[k] + w * (vs[k + 1] - vs[k]))
    raise _outside(pieces, x)


def _outside(pieces, x) -> OutsideSamples:
    held = ", ".join(f"[{lo:g}, {hi:g}]" for *_, lo, hi in pieces)
    return OutsideSamples(f"x={x} is outside the samples of the sampled plot (its pieces, in data x, are "
                          f"{held}): sample inside its range, or plot it over a range that holds x")


def _moving_chord(segs, x: Expr, uniform) -> tuple:
    """`chord` at an `x` that varies. Per piece a table of its segments, each held over two
    entries so a read inside one is that segment's numbers exactly (an interpolated read
    of a sample need not be, `X.sampled`); the segment is located by the samples' spacing
    (uniform in `uniform(x)`), then corrected by one against the samples' own x."""
    run = rise = X.lift(math.nan)
    w = uniform(x)
    for xs, ys, lo, hi in reversed(segs):
        m = len(xs) - 1
        rows = np.repeat(np.column_stack((xs[:-1], xs[1:], ys[:-1], ys[1:])), 2, axis=0)
        table = X.SampledTable(0, 2 * m - 1, rows)

        def seg(i, c, table=table):
            return X.sampled(table, 2 * i + .5, c)

        a, b = float(uniform(xs[0])), float(uniform(xs[-1]))
        i = X.lift(0.) if a == b else X.minimum(m - 1, X.maximum(0, X.floor((w - a) * (m / (b - a)))))
        i = X.where((i < m - 1) & (x >= seg(i, 1)), i + 1, i)
        i = X.where((i > 0) & (x < seg(i, 0)), i - 1, i)
        inside = (x >= lo) & (x <= hi)
        run = X.where(inside, seg(i, 1) - seg(i, 0), run)
        rise = X.where(inside, seg(i, 3) - seg(i, 2), rise)
    return run, rise


def _moving(tables, x: Expr, u: Expr, spacing) -> Expr:
    """The y units at data x `x` (units `u`) that vary: per piece the table of its samples,
    linear between them and held at its ends (ExprIR's Sampled), where the piece's plotted
    ends hold `x`; NaN outside the pieces."""
    out = X.lift(math.nan)
    for lo, hi, table in reversed(tables):
        if not isinstance(table, X.SampledTable):
            val = X.lift(table)
        elif spacing is None:
            val = X.sampled(table, u)
        else:
            # A standalone graph can be sampled uniformly in an exponent
            # but drawn straight in x. Locate the segment in the exponent,
            # interpolate along the actual chord between its stored x's.
            inverse = spacing.inverse_function
            a, b = inverse(lo), inverse(hi)
            last = table.domain_max
            i = X.minimum(last - 1, X.maximum(0, X.floor((inverse(x) - a) * last / (b - a))))
            left, right = X.sampled(table, i), X.sampled(table, i + 1)
            val = X.sampled(table, i + (x - left) / (right - left), 1)
        out = X.where((x >= lo) & (x <= hi), val, out)
    return out
