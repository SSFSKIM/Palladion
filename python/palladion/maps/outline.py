"""Lines of the Earth as outlines of the core (`MappedPath`): their points go through the formula (`projection`), each with the
detail it is good for, and one that is too fine to see, or behind the globe, isn't there."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import MappedPath
from palladion.ir import schema_fb as fb

from . import projection as pr
from .atlas import Lines, ball

_V = fb.PathVerb


def verbs_of(starts: np.ndarray, closed: bool) -> np.ndarray:
    n = int(starts[-1])
    v = np.full(n, _V.LineTo, np.uint8)
    v[starts[:-1]] = _V.MoveTo
    return np.insert(v, starts[1:], _V.Close) if closed else v


def _grown(v, detail, fine):
    """How far a point has come from the coarser line to its own place."""
    return pr.held(2 * (detail / fine - 1), 0, 1)


def on_globe(lines: Lines, view: pr.View, **kw) -> MappedPath:
    """Lines of a map that is a globe all the time."""
    n, c = ball(lines.at), ball(lines.whence)
    caps = np.repeat(lines.caps, lines.count, axis=0)
    # The coarser place lies on the straight way through the Earth, as the coarser line is drawn.
    data = np.c_[n, lines.detail, c, caps[:, :3], np.cos(np.minimum(caps[:, 3], math.pi))]
    return MappedPath(verbs_of(lines.starts, lines.closed), _finite(data), *globe_formula(view), **kw)


def globe_formula(view: pr.View) -> tuple:
    def place(nx, ny, nz, detail, cx, cy, cz, *_):
        fine = pr.how_fine(view, 1 - pr._dot((nx, ny, nz), view.look))
        g = _grown(view, detail, fine)
        x, y, here = pr.seen(view, [c + (n - c) * g for n, c in zip((nx, ny, nz), (cx, cy, cz))])
        return x, y, pr.where(here, 1.0, 0.0)

    def keep(nx, ny, nz, detail, cx, cy, cz, mx, my, mz, r):
        fine = pr.how_fine(view, 1 - pr._dot((nx, ny, nz), view.look))
        near = pr._dot((mx, my, mz), view.e) > view.edge * r - view.side * np.sqrt(pr.most(1 - r * r, 0.0))
        return pr.where(near, detail - fine, -1.0)

    return place, keep


def on_sheet(lines: Lines, view: pr.View, *, everywhere: bool = True, **kw) -> MappedPath:
    """Lines of a map that is flat at some time. A line that the sheet's edge may divide has a second copy, which shows
    what is on the other side of it. `everywhere`: the edge may be at any meridian, else at the one of `view.cut` + pi, a
    number."""
    spans, count = lines.spans, lines.count
    turns = lines.turns if lines.turns is not None else np.zeros(len(count), bool)
    twice = ~turns
    if not everywhere:
        twice &= np.abs(pr.turned(spans[:, 0] - float(view.cut))) + spans[:, 1] > math.pi - 1e-9
    caps = lines.caps
    middle = np.arcsin(np.clip(caps[:, 2], -1, 1))
    r = np.where(turns, math.pi, caps[:, 3])

    def rows(which, sign):
        k = np.repeat(which, count)
        each = count[which]
        return np.c_[lines.at[k], lines.detail[k], lines.whence[k], np.repeat(spans[which, 0], each),
                     sign * np.repeat(np.maximum(spans[which, 1], 1e-6), each), np.repeat(middle[which], each), np.repeat(r[which], each)]

    every = np.ones(len(count), bool)
    data = np.concatenate([rows(every, 1), rows(twice, -1)])
    starts = np.r_[0, np.cumsum(np.r_[count, count[twice]])]
    return MappedPath(verbs_of(starts, lines.closed), _finite(data), *sheet_formula(view), **kw)


def sheet_formula(view: pr.View) -> tuple:
    def shifted(x, mid, half):
        r = pr.turned(mid - view.cut)
        other = pr.where(r > 0, 2 * math.pi, -2 * math.pi)
        return x - mid + r - pr.where(half < 0, other, 0.0), r

    whole = view.k > 1 - 1e-9  # a ball: nothing is cut

    def edged(x):
        return pr.where(whole, x, pr.held(x, -math.pi, math.pi))

    def away(x, y):
        a, b = pr.chart(view.shares, x, y)
        d = (a - view.a0) ** 2 + (b - view.b0) ** 2
        return pr.least(d * .5, 2.0)

    def place(lon, lat, detail, clon, clat, mid, half, *_):
        x, _r = shifted(lon, mid, half)
        fine = pr.how_fine(view, away(edged(x), lat))
        g = _grown(view, detail, fine)
        x, _r = shifted(clon + (lon - clon) * g, mid, half)
        at = edged(x)
        px, py, here = pr.seen(view, pr.on_sheet(view, at, clat + (lat - clat) * g))
        return px, py, pr.where(here & (whole | (abs(x) < math.pi)), 1.0, 0.0)

    def keep(lon, lat, detail, clon, clat, mid, half, midlat, r):
        x, shift = shifted(lon, mid, half)
        fine = pr.how_fine(view, away(edged(x), lat))
        there = pr.where(half > 0, True, ~whole & (abs(shift) - half > math.pi)) if not hasattr(half, "op") else \
            (half > 0) | (~whole & (abs(shift) - half > math.pi))
        n = pr.on_sheet(view, edged(pr.where(half > 0, shift, shift - pr.where(shift > 0, 2 * math.pi, -2 * math.pi))), midlat)
        # A line that lies wholly behind the ball: what would be drawn of it runs round the horizon.
        q = pr.least(1.3 * r, math.pi / 2)
        near = (r > 3) | (pr._dot(n, view.e) > view.edge * np.cos(q) - view.side * np.sin(q))
        return pr.where(there & near, detail - fine, -1.0)

    return place, keep


def _finite(data: np.ndarray) -> np.ndarray:
    return np.minimum(data, 1e6).astype(np.float32)
