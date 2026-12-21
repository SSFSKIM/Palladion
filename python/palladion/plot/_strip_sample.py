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
recorded of its axes (`graphing.py` `_probe`).
"""

from __future__ import annotations

import math
from functools import cache

import numpy as np

from palladion import expr as X
from palladion.core import SampledCurve
from palladion.expr import Expr

from ._values import constant

__all__ = ["sampler"]


def sampler(graph):
    """`x -> ordinate` of sampled plot `graph`, in data coordinates, as drawn: a float for
    a number `x`, an expression for one that varies (NaN outside the plot's pieces). The
    samples are read back once, here, so a partition makes one sampler for all its cells.
    The data are those of the axes `graph` was plotted on (Manim's strips read a plot's
    own function, whichever axes draw them).

    Raises NotImplementedError here for a graph whose samples have no data coordinates,
    and the callable raises ValueError for a number `x` outside the sampled pieces
    (beyond the range, or inside a declared discontinuity's gap)."""
    pieces, sx, sy = _pieces(graph)

    @cache
    def tables():
        return [(float(t[0]), float(t[-1]),
                 X.SampledTable(t[0], t[-1], vs) if t[-1] > t[0] else float(vs[0])) for t, vs in pieces]

    def at(x):
        if isinstance(x, Expr):
            c = constant(x)
            if c is None:
                return sy.function(_moving(tables(), sx.inverse_function(x)))
            x = c
        x = float(x)
        return float(sy.function(_fixed(pieces, sx.inverse_function(x) if math.isfinite(x) else math.nan, x)))

    return at


def _pieces(graph):
    """`(pieces, x scaling, y scaling)`: per sampled piece `(ts, vs)`, its samples in the
    axes' units, ascending in x."""
    name = type(graph).__name__
    if getattr(graph, "_formula", None) is not None:
        raise NotImplementedError(f"{name} is traced, not sampled: read its captured formula (graph._formula) "
                                  "at x, as the strips of a traced plot do")
    if not isinstance(getattr(graph, "node", None), SampledCurve):
        raise NotImplementedError(f"{name} is not a sampled curve: give a plot that axes.plot sampled "
                                  "(samples=n, or a function that does not trace)")
    plotted = getattr(graph, "_plotted_on", None)
    if plotted is None:
        raise NotImplementedError(f"{name} was not made by axes.plot, so its samples have no data coordinates: "
                                  "plot it with axes.plot(fn, x_range, samples=n)")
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
    rows = np.asarray(graph.node.values, dtype=np.float64)
    with np.errstate(invalid="ignore", over="ignore"):
        beta = (inv @ (rows - p0).T)[1]
        vs_all = v0 + beta * (v1 - v0)
    times = graph._boundary_times()
    count = len(times) // 2
    n = (len(rows) + 1) // count - 1
    if n < 2 or count * (n + 1) - 1 != len(rows):
        raise NotImplementedError(f"{name}: its samples do not match its range's pieces (its node was replaced "
                                  "since the plot): plot it again")
    pieces = []
    for j, (t1, t2) in enumerate(zip(times[0::2], times[1::2], strict=True)):
        ts = np.linspace(t1, t2, n)  # the parameters the plot sampled (`functions.py` `_curve_node`)
        vs = vs_all[j * (n + 1): j * (n + 1) + n]
        if not np.isfinite(vs).all():  # a plot refuses a sample that is not finite (its z is NaN); a guard
            raise NotImplementedError(f"{name}: a sample is not finite, so its piece is not one drawn line: "
                                      "plot it with a discontinuity there")
        pieces.append((ts, vs) if ts[0] <= ts[-1] else (ts[::-1], vs[::-1]))
    return pieces, sx, sy


def _fixed(pieces, u: float, x: float) -> float:
    """The y units at x units `u` (`x` itself named in a refusal)."""
    for ts, vs in pieces:
        if not ts[0] <= u <= ts[-1]:
            continue
        k = min(max(int(np.searchsorted(ts, u, side="right")) - 1, 0), len(ts) - 2)
        if u == ts[k] or u == ts[k + 1]:  # a sample itself, exactly
            return float(vs[k] if u == ts[k] else vs[k + 1])
        w = (u - ts[k]) / (ts[k + 1] - ts[k])
        return float(vs[k] + w * (vs[k + 1] - vs[k]))
    spans = ", ".join(f"[{ts[0]:g}, {ts[-1]:g}]" for ts, *_ in pieces)
    raise ValueError(f"x={x} is outside the samples of the sampled plot (its pieces, in the x axis's units, are "
                     f"{spans}): sample inside its range, or plot it over a range that holds x")


def _moving(tables, u: Expr) -> Expr:
    """The y units at x units `u` that vary: per piece the table of its samples, linear
    between them (ExprIR's Sampled), NaN outside the pieces."""
    out = X.lift(math.nan)
    for lo, hi, table in reversed(tables):
        val = X.sampled(table, u) if hi > lo else X.lift(table)
        out = X.where((u >= lo) & (u <= hi), val, out)
    return out
