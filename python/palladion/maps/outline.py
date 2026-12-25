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


def _width(facing):
    """A line's width as a share: none where its points were moved to the horizon, and less near it, where many lines crowd."""
    return pr.where(facing >= 0, pr.least(.3 + 4 * facing, 1.0), 0.0)


def globe_rows(lines: Lines) -> np.ndarray:
    """What the points of a map that is a globe all the time bring: the place, its detail, the coarser place (which lies on
    the straight way through the Earth, as the coarser line is drawn) and the cap that holds its ring."""
    caps = np.repeat(lines.caps, lines.count, axis=0)
    return _finite(np.c_[ball(lines.at), lines.detail, ball(lines.whence), caps[:, :3], np.cos(np.minimum(caps[:, 3], math.pi))])


def on_globe(lines: Lines, view: pr.View, **kw) -> MappedPath:
    return MappedPath(verbs_of(lines.starts, lines.closed), globe_rows(lines), *globe_formula(view), **kw)


def globe_formula(view: pr.View, frame: pr.View | None = None) -> tuple:
    """Where a point is, by the view of an instant, and whether it is there, by the view of the frame: a line has the same
    points at the opening of the shutter and at its close."""
    frame = frame or view

    def place(nx, ny, nz, detail, cx, cy, cz, *_):
        fine = pr.how_fine(view, 2 - 2 * pr._dot((nx, ny, nz), view.look))
        g = _grown(view, detail, fine)
        x, y, here = pr.seen(view, [c + (n - c) * g for n, c in zip((nx, ny, nz), (cx, cy, cz))])
        return x, y, _width(here)

    def keep(nx, ny, nz, detail, cx, cy, cz, mx, my, mz, r):
        fine = pr.how_fine(frame, 2 - 2 * pr._dot((nx, ny, nz), frame.look))
        near = pr._dot((mx, my, mz), frame.e) > frame.edge * r - frame.side * np.sqrt(pr.most(1 - r * r, 0.0))
        return pr.where(near, detail - fine, -1.0)

    return place, keep


def sheet_rows(lines: Lines, stretch=None, cuts=None) -> tuple[np.ndarray, np.ndarray]:
    """What the points of a map that is flat at some time bring, and where its lines start: the longitude and latitude, the
    detail, the coarser place's, the middle of the line's longitudes and half their width, the direction on the Earth and the
    cap that holds the line. A line that the sheet's edge may divide is there twice, the second time for what is on the other
    side (its width below 0): one that comes to the meridian opposite any of `cuts`, the middles that the map has at some time, or
    every one if that is None. `stretch`: by how much a flat map makes a latitude larger than it is, so that what it shows large is fine."""
    spans, count = lines.spans, lines.count
    turns = lines.turns if lines.turns is not None else np.zeros(len(count), bool)
    twice = ~turns
    if cuts is not None:
        twice &= np.any([np.abs(pr.turned(spans[:, 0] - c)) + spans[:, 1] > math.pi - .12 for c in cuts], axis=0)
    caps = np.c_[lines.caps[:, :3], np.cos(np.where(turns, math.pi, np.minimum(lines.caps[:, 3], math.pi)))]
    n = ball(lines.at)
    detail = lines.detail if stretch is None else lines.detail * stretch(lines.at[:, 1])

    def rows(which, sign):
        k = np.repeat(which, count)
        each = count[which]
        return np.c_[lines.at[k], detail[k], lines.whence[k], np.repeat(spans[which, 0], each),
                     sign * np.repeat(np.maximum(spans[which, 1], 1e-6), each), n[k], np.repeat(caps[which], each, axis=0)]

    data = np.concatenate([rows(np.ones(len(count), bool), 1), rows(twice, -1)])
    return _finite(data), np.r_[0, np.cumsum(np.r_[count, count[twice]])]


def sheet_formula(view: pr.View, frame: pr.View | None = None) -> tuple:
    frame = frame or view
    whole = view.k > 1 - 1e-9  # a ball: nothing is cut

    def shifted(x, v, mid, half):
        r = pr.turned(mid - v.cut)
        return x - mid + r - pr.where(half < 0, pr.where(r > 0, 2 * math.pi, -2 * math.pi), 0.0)

    def place(lon, lat, detail, clon, clat, mid, half, nx, ny, nz, *_):
        g = _grown(view, detail, pr.how_fine(view, 2 - 2 * pr._dot((nx, ny, nz), view.look)))
        x = shifted(clon + (lon - clon) * g, view, mid, half)
        inside = whole | (abs(x) < math.pi)
        px, py, here = pr.seen(view, pr.on_sheet(view, pr.where(inside, x, pr.held(x, -math.pi, math.pi)), clat + (lat - clat) * g))
        return px, py, pr.where(inside, _width(here), 0.0)

    def keep(lon, lat, detail, clon, clat, mid, half, nx, ny, nz, mx, my, mz, r):
        ball_ = frame.k > 1 - 1e-9
        fine = pr.how_fine(frame, 2 - 2 * pr._dot((nx, ny, nz), frame.look))
        # Of a ball, what lies wholly behind it isn't there: what would be drawn runs round the horizon.
        near = pr._dot((mx, my, mz), frame.behind) > frame.edge * r - frame.side * np.sqrt(pr.most(1 - r * r, 0.0))
        # Of a sheet, not what lies round the place opposite, which would close round the disc; the second copy only while
        # the edge divides the line.
        divided = ((half > 0) | (abs(pr.turned(mid - frame.cut)) - half > math.pi)) & (pr._dot((mx, my, mz), frame.opposite) < r)
        return pr.where(pr.where(ball_, near & (half > 0), divided), detail - fine, -1.0)

    return place, keep


SIDE = 240


def sea_rows(flat: bool) -> np.ndarray:
    """The edge of the sea: for each point its place on the horizon, from -1 to 1 with 0 at the place of the horizon that is
    nearest to what is looked at, and, `flat`, on the sheet's own edge: which side (1 right, -1 left) and how far up it, from
    -1 to 1 with 0 opposite to what is looked at, where the edge crosses over behind a globe."""
    t = (np.arange(2 * SIDE) + .5) / SIDE - 1
    if not flat:
        return t[:, None].astype(np.float32)
    up = np.linspace(-1, 1, SIDE)
    # Round the horizon from the bottom to the right, the top and the left, as round the sheet.
    return np.c_[t, np.repeat([1, -1], SIDE), np.r_[up, -up]].astype(np.float32)


def sea_formula(view: pr.View, flat: bool):
    view = view._replace(out=0)
    # Two directions across the way to the eye: the first towards what is looked at.
    e, n = view.e, view.look

    def horizon(t):
        along = [a - pr._dot(e, n) * b for a, b in zip(n, e)]
        off = pr._dot(along, along)
        # The view stands straight above: any will do.
        other = [-e[2] * e[0], -e[2] * e[1], 1 - e[2] * e[2]]
        lies = off > 1e-9
        u = [pr.where(lies, a, b) for a, b in zip(along, other)]
        size = np.sqrt(pr._dot(u, u))
        u = [a / size for a in u]
        v = (e[1] * u[2] - e[2] * u[1], e[2] * u[0] - e[0] * u[2], e[0] * u[1] - e[1] * u[0])
        t = math.pi * (.12 * t + .88 * t * t * t)
        c, s = np.cos(t), np.sin(t)
        return pr.seen(view, [view.edge * 1.0000001 * w + view.side * (c * a + s * b) for w, a, b in zip(e, u, v)])[:2]

    if not flat:
        return horizon

    def edge(t, side, up):
        opposite = pr.held(-view.lat, -math.pi / 2 + .02, math.pi / 2 - .02)
        reach = pr.where(up > 0, math.pi / 2 - opposite, math.pi / 2 + opposite)
        lat = opposite + reach * (.25 * up + .75 * up * up * up)
        a, b, _ = pr.seen(view, pr.on_sheet(view, side * math.pi, lat))
        c, d = horizon(t)
        ball = view.k > .9985
        return pr.where(ball, c, a), pr.where(ball, d, b)

    return edge


def _finite(data: np.ndarray) -> np.ndarray:
    return np.minimum(data, 1e6).astype(np.float32)
