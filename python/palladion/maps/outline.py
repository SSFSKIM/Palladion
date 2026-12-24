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


def globe_rows(lines: Lines) -> np.ndarray:
    """What the points of a map that is a globe all the time bring: the place, its detail, the coarser place (which lies on
    the straight way through the Earth, as the coarser line is drawn) and the cap that holds its ring."""
    caps = np.repeat(lines.caps, lines.count, axis=0)
    return _finite(np.c_[ball(lines.at), lines.detail, ball(lines.whence), caps[:, :3], np.cos(np.minimum(caps[:, 3], math.pi))])


def on_globe(lines: Lines, view: pr.View, **kw) -> MappedPath:
    return MappedPath(verbs_of(lines.starts, lines.closed), globe_rows(lines), *globe_formula(view), **kw)


def globe_formula(view: pr.View) -> tuple:
    def place(nx, ny, nz, detail, cx, cy, cz, *_):
        fine = pr.how_fine(view, 2 - 2 * pr._dot((nx, ny, nz), view.look))
        g = _grown(view, detail, fine)
        x, y, here = pr.seen(view, [c + (n - c) * g for n, c in zip((nx, ny, nz), (cx, cy, cz))])
        return x, y, pr.where(here, 1.0, 0.0)

    def keep(nx, ny, nz, detail, cx, cy, cz, mx, my, mz, r):
        fine = pr.how_fine(view, 2 - 2 * pr._dot((nx, ny, nz), view.look))
        near = pr._dot((mx, my, mz), view.e) > view.edge * r - view.side * np.sqrt(pr.most(1 - r * r, 0.0))
        return pr.where(near, detail - fine, -1.0)

    return place, keep


def sheet_rows(lines: Lines, cut: float | None = None) -> tuple[np.ndarray, np.ndarray]:
    """What the points of a map that is flat at some time bring, and where its lines start. A line that the sheet's edge may
    divide is there twice, the second time for what is on the other side: one that comes to the meridian opposite `cut`, the
    map's middle, or every one if that is None and may be anywhere."""
    spans, count = lines.spans, lines.count
    turns = lines.turns if lines.turns is not None else np.zeros(len(count), bool)
    twice = ~turns
    if cut is not None:
        twice &= np.abs(pr.turned(spans[:, 0] - cut)) + spans[:, 1] > math.pi - 1e-9
    caps = lines.caps
    middle = np.arcsin(np.clip(caps[:, 2], -1, 1))
    r = np.where(turns, math.pi, caps[:, 3])

    def rows(which, sign):
        k = np.repeat(which, count)
        each = count[which]
        return np.c_[lines.at[k], lines.detail[k], lines.whence[k], np.repeat(spans[which, 0], each),
                     sign * np.repeat(np.maximum(spans[which, 1], 1e-6), each), np.repeat(middle[which], each), np.repeat(r[which], each)]

    data = np.concatenate([rows(np.ones(len(count), bool), 1), rows(twice, -1)])
    return _finite(data), np.r_[0, np.cumsum(np.r_[count, count[twice]])]


def on_sheet(lines: Lines, view: pr.View, *, cut: float | None = None, **kw) -> MappedPath:
    data, starts = sheet_rows(lines, cut)
    return MappedPath(verbs_of(starts, lines.closed), data, *sheet_formula(view), **kw)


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
        return (a - view.a0) ** 2 + (b - view.b0) ** 2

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
        there = (half > 0) | (~whole & (abs(shift) - half > math.pi))
        n = pr.on_sheet(view, edged(pr.where(half > 0, shift, shift - pr.where(shift > 0, 2 * math.pi, -2 * math.pi))), midlat)
        # A line that lies wholly behind the ball: what would be drawn of it runs round the horizon.
        q = pr.least(1.3 * r, math.pi / 2)
        near = (r > 3) | (pr._dot(n, view.e) > view.edge * np.cos(q) - view.side * np.sin(q))
        return pr.where(there & near, detail - fine, -1.0)

    return place, keep


def _finite(data: np.ndarray) -> np.ndarray:
    return np.minimum(data, 1e6).astype(np.float32)
