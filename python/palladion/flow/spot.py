"""`curve.at(share=...)` and `curve.at(distance=...)`: a place along a line, for whatever is to stand or go there."""

from __future__ import annotations

import contextlib
import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import linear_of
from palladion.mobject.handle import is_view
from palladion.mobject.values import fold, is_expr, point
from palladion.rows import Rows

from . import course as C
from .ways import ways

_SHARES = 2048  # at which the length of a drawn path is known by the share that Manim's walk gives


class Spot(NamedTuple):
    """A place along a line. `place`, the point; `turn`, by which what points right points along the line: an angle, or in space the
    four numbers of `quaternion`; `ahead`, `left` and `up`, the directions there. `spot.beside(.3)` is a point so far to its left."""

    place: np.ndarray
    turn: object
    ahead: np.ndarray
    left: np.ndarray
    up: np.ndarray

    def beside(self, offset, up=0.0) -> np.ndarray:
        """The point `offset` to the left of the line there, below 0 to its right, and in space `up` above it."""
        out = [p + offset * a for p, a in zip(self.place, self.left, strict=True)]
        return point([p + up * a for p, a in zip(out, self.up, strict=True)] if is_expr(fold(up)) or fold(up) != 0 else out)


class Measured:
    """The ways of a curve by their true length, kept with the curve while its points stay."""

    def __init__(self, found: list, solid: bool):
        one = lambda s, d, p: np.ones(np.shape(s))  # noqa: E731
        self.ways, self.solid = found, solid
        self.tracks = [C.Track(w, one, one, None, 0.0, solid) for w in found]
        self.first = np.cumsum([0, *(t.samples + 1 for t in self.tracks)])[:-1].tolist()
        self.starts = np.cumsum([0.0, *(t.long for t in self.tracks)])
        names = ("place", "ahead", *(("up",) if solid else ()))
        self.values = {n: np.concatenate([getattr(t, n) for t in self.tracks]) for n in names}
        self.table = None

    def read(self, name: str, i, k: int):
        """A component of a sample's: of one that a number names, or an expression."""
        if not is_expr(i):
            return float(self.values[name][int(i), k])
        if self.table is None:
            self.table = Rows(len(self.values["place"]), **self.values)
        return getattr(self.table[i], name)[k]

    def on(self, k: int, far, M, live: bool) -> tuple:
        """The point of the way `k` at `far` scene units from its start, and where the line goes and what is up there, all in the
        coordinates of its node; `M`: where that stands."""
        t = self.tracks[k]
        dims = 3 if self.solid else 2
        if t.way.formula is None:
            by = C.grown(t, M) if live else 1.0
            share = far / (t.long * by)
            share = share - X.floor(share) if t.way.closed else X.minimum(X.maximum(share, 0.0), 1.0)
            x = fold(X.lift(share) * t.samples)
            i = fold(X.floor(X.minimum(x, t.samples - .5)))
            f = fold(x - i)
            i = fold(i + self.first[k])
            mixed = lambda name: [fold(a + (self.read(name, i + 1, d) - a) * f) for d in range(dims) for a in (self.read(name, i, d),)]  # noqa: E731
            return mixed("place"), mixed("ahead"), mixed("up") if self.solid else None
        long, measure = self.long(k)
        by = C.grown(t, M) * t.unit if live else t.unit
        i, f, _ = C.along(t.samples, t.samples, X.minimum(X.maximum(far / by, 0.0), long), measure)
        u, h = (i + f) / t.samples, .5 / t.samples
        a, b = t.way.formula(X.maximum(u - h, 0.0)), t.way.formula(X.minimum(u + h, 1.0))
        p, q = t.way.formula(i / t.samples), t.way.formula((i + 1) / t.samples)
        ahead = [X.lift(y) - x for x, y in zip(a, b, strict=True)][:dims]
        return [X.lift(x) + (X.lift(y) - x) * f for x, y in zip(p, q, strict=True)][:dims], ahead, [0.0, 0.0, 1.0] if self.solid else None

    def long(self, k: int) -> tuple:
        """How long a way that a value shapes is now in its own units, and its samples' ends."""
        t = self.tracks[k]
        ends = lambda j: (list(t.way.formula(X.lift(j) / t.samples))[:3 if self.solid else 2], 1.0)  # noqa: E731
        return C.length(t.samples, ends)[1], ends


def _measured(curve) -> Measured:
    found = ways(curve)
    held = found[0].node.__dict__
    kept = held.get("_measured_ways")
    if kept is None or len(kept.ways) != len(found) or not all(_same(a, b) for a, b in zip(kept.ways, found, strict=True)):
        from palladion.three_d.curve import Curve3D

        kept = held["_measured_ways"] = Measured(found, isinstance(curve, Curve3D))
    return kept


def _same(a, b) -> bool:
    if a.node is not b.node or a.points is None or b.points is None or not np.array_equal(a.base, b.base):
        return False
    return a.points.shape == b.points.shape and np.array_equal(a.points, b.points)


def _where(node, live: bool) -> list:
    """A node's transform in the scene: at every moment, or as it is made."""
    if node is None or live:
        return C.world(node)
    A = np.eye(3, 4, dtype=object)
    while node is not None:
        L, t = np.asarray(linear_of(node), dtype=object), node.base("translation")
        A = np.array([[C._dot(L[r], A[:, c]) + (t[r] if c == 3 else 0.0) for c in range(4)] for r in range(3)], dtype=object)
        node = node.parent
    return [[fold(v) for v in row] for row in A]


def spot(curve, share=None, distance=None) -> Spot:
    """`curve.at(share=...)` or `curve.at(distance=...)`."""
    if (share is None) == (distance is None):
        raise TypeError(f"{type(curve).__name__}.at(): say share=, from 0 at the start to 1 at the end, or distance=, scene units from the start")
    live = is_view(curve)
    if live and curve._vs.captured:
        raise NotImplementedError("`.animate.at(...)`: read the place of the object, `curve.at(...)`, or of `curve.live`, and give it to what moves")
    real = curve._real if live else curve
    m = _measured(real)
    place = None
    if share is not None:
        share = fold(share)
        try:
            place = curve.point_from_proportion(share)
        except (NotImplementedError, DiagnosticError):  # no path of Manim's: by its length
            if not is_expr(share) and not 0 <= share <= 1:
                raise ValueError(f"Alpha {share} not between 0 and 1.") from None
        distance = _by_share(real, m, share) if place is not None else share * _whole(m, live)
    elif live:  # and has the build see that no animation gives the path other points (`mobject/constant_points.py`)
        with contextlib.suppress(NotImplementedError, TypeError, DiagnosticError):
            curve.point_from_proportion(.5)
    distance = fold(distance)
    if not is_expr(distance) and not math.isfinite(distance):
        raise ValueError(f"at(distance={distance}): a finite number of scene units")
    parts = []
    for k, w in enumerate(m.ways):
        M = _where(w.node, live)
        p, d, u = m.on(k, distance - float(m.starts[k]), M, live)
        parts.append([*C.stood(M, p, d, u)])
    at, ahead, left, up = parts[0] if len(parts) == 1 else [
        [_pick(m, distance, [part[j][d] for part in parts]) for d in range(len(parts[0][j]))] for j in range(4)]
    three = lambda v: point([*v, 0.0][:3])  # noqa: E731
    turn = C.quaternion(ahead, left, up) if m.solid else fold(X.atan2(X.lift(ahead[1]), ahead[0]))
    turn = tuple(fold(v) for v in turn) if m.solid else turn
    return Spot(three(at) if place is None else place, turn, three(ahead), three(left), three(up) if m.solid else point([0.0, 0.0, 1.0]))


def _whole(m: Measured, live: bool):
    total = 0.0
    for k, w in enumerate(m.ways):
        t = m.tracks[k]
        by = C.grown(t, _where(w.node, live)) if live else 1.0
        total = total + (t.long * by if w.formula is None else m.long(k)[0] * t.unit * by)
    return total


def _pick(m: Measured, distance, values: list):
    """Of the ways one after another, that on which `distance` lies."""
    out = values[-1]
    for k in range(len(values) - 2, -1, -1):
        out = X.where(X.lift(distance) <= float(m.starts[k + 1]), values[k], out)
    return fold(out)


def _by_share(curve, m: Measured, share):
    """How far along the line Manim's share of a drawn path is: within one of its curves that goes by the curve's parameter."""
    if m.ways[0].formula is not None:  # one curve that a value shapes: straight or nearly
        return share * _whole(m, False)
    if not hasattr(m, "shares"):
        m.shares = None
        path = curve._drawn_path() if hasattr(curve, "_drawn_path") else curve
        whole = path._numeric_curves("at")[0] if hasattr(path, "_numeric_curves") else None
        if whole is not None:
            c = np.asarray(whole.points if hasattr(whole, "points") else whole, float)
            c = c[:len(c) // 4 * 4].reshape(-1, 4, 3)
            long = np.array([float(v) for v in path._curve_lengths(c.reshape(-1, 3))])
            before = np.r_[0.0, np.cumsum(long)]
            s = np.linspace(0, 1, _SHARES + 1) * before[-1]
            n = np.clip(np.searchsorted(before[1:], s), 0, len(c) - 1)
            t = np.where(long[n] > 0, (s - before[n]) / np.where(long[n] > 0, long[n], 1), 0)[:, None]
            r = 1 - t
            p = r**3 * c[n, 0] + 3 * r * r * t * c[n, 1] + 3 * r * t * t * c[n, 2] + t**3 * c[n, 3]
            jump = np.linalg.norm(np.diff(p, axis=0), axis=1)
            jump[np.isin(n[1:], np.flatnonzero(np.linalg.norm(c[1:, 0] - c[:-1, 3], axis=1) > 1e-6) + 1) & (n[1:] != n[:-1])] = 0  # from a stroke to the next
            far = np.r_[0.0, np.cumsum(jump)]
            m.shares = Rows(_SHARES + 1, far=far * (m.starts[-1] / far[-1])), far * (m.starts[-1] / far[-1])
    if m.shares is None:
        return share * float(m.starts[-1])
    rows, far = m.shares
    if not is_expr(share):
        return float(np.interp(share, np.linspace(0, 1, _SHARES + 1), far))
    x = X.minimum(X.maximum(share, 0.0), 1.0) * _SHARES
    i = X.floor(X.minimum(x, _SHARES - .5))
    a, b = rows[i].far, rows[i + 1].far
    return a + (b - a) * (x - i)


__all__ = ["Spot", "spot"]
