"""A point at a proportion of a path that is an expression (C3 V5, M1; AD6).

Manim's `VMobject.point_from_proportion(alpha)` (Manim CE 0.20.1, MIT; licences beside
this file) walks the path's cubic curves with a table of their lengths (each the sum of
nine chords between ten samples, `get_nth_curve_length`) and returns the first curve
whose cumulative length reaches `alpha` times the total, evaluated at the residue. Over
a path whose control points are numbers that table is a constant, so a proportion that
is an expression lowers to a choice over the curves: one select per curve on the
cumulative length the target reaches, the curve's Bezier at the expression residue.
Every number is Manim's, computed with Manim's operations in Manim's order, so the
expression evaluated at a number is the number form's point.

The lengths may themselves be expressions (`point_at`): a reader that follows a path
the timeline moves takes the table of the path as it is at each instant.

What an expression cannot do is raise at the frame: Manim refuses a proportion outside
[0, 1], and here an expression proportion outside it holds the nearer end of the path. A
number outside [0, 1] still raises, as Manim's does (`VMobject.point_from_proportion`).
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X

from .frame import Placed
from .values import fold, is_expr


def curve_lengths(curves: np.ndarray, sample_points: int = 10) -> list[float]:
    """Manim's length of each cubic of `curves` (n x 3, four points per curve): the sum
    of the chords between `sample_points` samples (`get_nth_curve_length`)."""
    out = []
    for n in range(len(curves) // 4):
        samples = sample_curve(curves[4 * n:4 * (n + 1)], sample_points)
        out.append(np.sum(np.linalg.norm(samples[1:] - samples[:-1], axis=1)))
    return out


def sample_curve(control: np.ndarray, sample_points: int = 10) -> np.ndarray:
    """The cubic's points at `sample_points` evenly spaced parameters, as Manim samples it."""
    return np.array([cubic(control, a) for a in np.linspace(0, 1, sample_points)])


def cubic(P, t):
    """Manim's cubic Bezier (`utils.bezier.bezier`) at `t`, a number or an expression, by
    component, in Manim's order of operations."""
    t2 = t * t
    t3 = t2 * t
    mt = 1 - t
    mt2 = mt * mt
    mt3 = mt2 * mt
    if not is_expr(t):
        return mt3 * P[0] + 3 * t * mt2 * P[1] + 3 * t2 * mt * P[2] + t3 * P[3]
    a, b, c = 3 * t * mt2, 3 * t2 * mt, t3
    return tuple(_sum4(mt3, P[0][d], a, P[1][d], b, P[2][d], c, P[3][d]) for d in range(3))


def _sum4(w0, p0, w1, p1, w2, p2, w3, p3):
    """`w0 p0 + w1 p1 + w2 p2 + w3 p3` left to right, as numpy adds Manim's four terms; a
    control point's component of 0 adds nothing (its term is a signed zero)."""
    total = None
    for w, p in ((w0, p0), (w1, p1), (w2, p2), (w3, p3)):
        if not is_expr(p):
            p = float(p)
            if p == 0:
                continue
        term = w * p
        total = term if total is None else total + term
    return 0.0 if total is None else total


def point_at(curves: np.ndarray, alpha, lengths=None) -> tuple:
    """The point at proportion `alpha` (an expression) of the path whose control points are
    `curves` (numbers, n x 3, four per cubic, as Manim stores them: points after the last
    complete cubic, a new path's start, belong to no curve), with the curves' `lengths`
    (numbers, or expressions of the instant; Manim's table of `curves` by default):
    three expressions.

    Manim's walk, as selects: the target is `alpha` times the total; curve n is taken
    where the target is at most the cumulative length through it and no earlier curve
    was, at the residue `(target - before) / length` (0 for a curve of no length); at
    `alpha == 1` the last point stored (a trailing start included). A proportion outside
    [0, 1] is held at the nearer end, where Manim raises."""
    curves = np.asarray(curves, dtype=float)
    if len(curves) < 4:
        raise ValueError("point_at: a path of no complete cubic curve has no proportion (Manim's walk finds none)")
    if lengths is None:
        lengths = curve_lengths(curves)
    alpha = X.minimum(X.maximum(alpha, 0.0), 1.0)
    total = sum(lengths)  # Manim's `sum(...)`: from 0, in order
    target = alpha * total
    count = len(curves) // 4
    # Manim's `current_length`, before each curve and after the last
    before = [0]
    for length in lengths:
        before.append(before[-1] + length)
    result = None
    for n in reversed(range(count)):
        length = fold(lengths[n])
        if is_expr(length):
            residue = X.where(X.eq(length, 0.0), 0.0, (target - before[n]) / X.where(X.eq(length, 0.0), 1.0, length))
        else:
            residue = (target - before[n]) / length if length != 0 else 0.0
        at = tuple(cubic(curves[4 * n:4 * (n + 1)], residue))
        if result is None:  # the last curve: also where no cumulative length is reached (NaN)
            result = at
            continue
        reached = target <= before[n + 1]
        result = tuple(_select(reached, a, r) for a, r in zip(at, result, strict=True))
    last = curves[-1]
    end = X.eq(alpha, 1.0)
    return tuple(_select(end, float(last[d]), result[d]) for d in range(3))


def _select(cond, a, b):
    """`where(cond, a, b)`, or the one number both branches are (a plane path's z)."""
    if not is_expr(a) and not is_expr(b) and float(a) == float(b):
        return float(a)
    return X.where(cond, a, b)


def point_from_proportion(path, alpha):
    """`path.point_from_proportion(alpha)` for an `alpha` that is an expression: a point of
    expressions in the scene's coordinates, the path's base state (its curves as they
    read, plus a translation that is an expression). Multiple curves require a constant
    length table; VMobject handles a single moving cubic directly."""
    from .values import point

    path.throw_error_if_no_points()
    a, off = path._numeric_curves("point_from_proportion")
    if isinstance(a, Placed):  # a share of the length is one whatever the size
        p = a.at(point_at(a.points, alpha, path._curve_lengths(a.points)))
    else:
        p = point_at(a, alpha, path._curve_lengths(a))
    return point([p[d] if off[d] is None else off[d] + p[d] for d in range(3)])


__all__ = ["curve_lengths", "cubic", "point_at", "point_from_proportion", "sample_curve"]
