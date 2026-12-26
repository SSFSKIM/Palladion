"""Lines of the Earth as outlines of the core (`MappedPath`): their points go through the formula (`projection`), each with the
detail it is good for, and one that is too fine to see, or behind the globe, isn't there."""

from __future__ import annotations

import math

import numpy as np

from palladion.ir import schema_fb as fb

from . import projection as pr
from .areas import Lines, area, ball, inside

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


def _clear(view: pr.View, cap: tuple, r, closed: bool):
    """Whether the cap of a line, its middle and the cosine of its size, doesn't hold the place opposite to the eye, or there is none. An open line may."""
    return True if not closed else (pr._dot(cap, view.opposite) < r) | (pr._dot(view.opposite, view.opposite) < .5)


def globe_rows(lines: Lines, stretch=None) -> np.ndarray:
    """What the points of a map that is a globe all the time bring: the place, its detail, the coarser place (which lies on
    the straight way through the Earth, as the coarser line is drawn) and the cap that holds its ring."""
    caps = np.repeat(lines.caps, lines.count, axis=0)
    detail = lines.detail if stretch is None else lines.detail * stretch(lines.at)
    return _finite(np.c_[ball(lines.at), detail, ball(lines.whence), caps[:, :3], np.cos(np.minimum(caps[:, 3], math.pi))])


def globe_formula(view: pr.View, frame: pr.View | None = None, closed: bool = True) -> tuple:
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


#: How far the edge of what is cut out of a land round the place opposite to a map's middle is from it, in radians.
_HOLE = 1e-4


def _bent(lines: Lines, there: np.ndarray) -> Lines:
    """With points between those that are far apart as seen from the direction `there`, round which a map draws a short way as a long arc."""
    n = ball(lines.at)
    after = np.arange(1, len(n) + 1)
    after[lines.starts[1:] - 1] = lines.starts[:-1] if lines.closed else lines.starts[1:] - 1
    a, b = (v - (v @ there)[:, None] * there for v in (n, n[after]))
    turn = np.abs(np.arctan2(np.cross(a, b) @ there, (a * b).sum(1)))
    many = np.where(n @ there > 0, np.clip(np.ceil(turn / .03), 1, 100), 1).astype(int)
    if lines.turns is not None:
        many[np.repeat(lines.turns, lines.count)] = 1
    if many.max() == 1:
        return lines
    k = np.repeat(np.arange(len(n)), many)
    t = (np.arange(len(k)) - np.repeat(np.r_[0, np.cumsum(many)[:-1]], many)) / many[k]
    step = lines.at[after] - lines.at
    step[:, 0] = pr.turned(step[:, 0])
    at = lines.at[k] + step[k] * t[:, None]
    own = t == 0
    count = np.add.reduceat(many, lines.starts[:-1])
    return Lines(at, np.where(own, lines.detail[k], np.inf), np.where(own[:, None], lines.whence[k], at), np.r_[0, np.cumsum(count)], lines.closed, lines.turns)


def about_points(lines: Lines, middles: list) -> Lines:
    """Closed lines as a map about any of the points `middles` has them. A ring round a pole goes round once. Land that holds the place opposite to a middle has
    a hole there: nothing on a globe, and on the flat map the whole edge, up to which that land goes."""
    if not len(lines):
        return lines
    for o in middles:
        lines = _bent(lines, -ball(np.array(o)))
    if not lines.closed:
        return lines
    turns = lines.turns if lines.turns is not None else np.zeros(len(lines), bool)
    count, keep = lines.count.copy(), np.ones(len(lines.at), bool)
    for k in np.flatnonzero(turns):  # there twice, and then the way to the pole and back (areas.Areas.rings)
        count[k] = (count[k] - 3) // 2
        keep[lines.starts[k] + count[k]:lines.starts[k + 1]] = False
    parts, starts = [(lines.at[keep], lines.detail[keep], lines.whence[keep])], np.r_[0, np.cumsum(count)]
    out = Lines(*parts[0], starts, True, np.zeros(len(count), bool))
    more = []
    for lon, lat in middles:
        there = np.array([pr.turned(lon + math.pi), -lat])
        round_ = 0.0
        for k in np.flatnonzero(np.arccos(np.clip(out.caps[:, :3] @ ball(there), -1, 1)) <= out.caps[:, 3] + 1e-6):
            ring = out.at[starts[k]:starts[k + 1]]
            if turns[k]:
                pole = lines.at[lines.starts[k + 1] - 1, 1]
                end = ring[0, 0] + math.copysign(2 * math.pi, lines.at[lines.starts[k + 1] - 3, 0] - ring[0, 0])
                ring = np.r_[ring, [[end, ring[0, 1]], [end, pole], [ring[0, 0], pole]]]
            if inside(np.degrees([there]), [Lines(ring, np.zeros(len(ring)), ring, np.array([0, len(ring)]))])[0]:
                round_ += math.copysign(1, area(ring))
        if round_:
            t = np.linspace(0, 2 * math.pi, 240, endpoint=False) * -np.sign(round_)
            e, n = (np.array(w) for w in pr.across(*there))
            d = math.cos(_HOLE) * ball(there) + math.sin(_HOLE) * (np.cos(t)[:, None] * e + np.sin(t)[:, None] * n)
            at = np.c_[np.arctan2(d[:, 1], d[:, 0]), np.arcsin(np.clip(d[:, 2], -1, 1))]
            more.append((at, np.full(len(at), np.inf), at))
    if not more:
        return out
    parts += more
    return Lines(*(np.concatenate(c) for c in zip(*parts)), np.r_[starts, starts[-1] + np.cumsum([len(m[0]) for m in more])], True, np.zeros(len(count) + len(more), bool))


def point_formula(view: pr.View, frame: pr.View | None = None, closed: bool = True) -> tuple:
    """As `globe_formula`, of a map about a point, whose ball opens from the place opposite to its middle."""
    frame = frame or view

    def place(nx, ny, nz, detail, cx, cy, cz, *_):
        g = _grown(view, detail, pr.how_fine(view, 2 - 2 * pr._dot((nx, ny, nz), view.look)))
        n, beyond = pr.laid(view, [c + (n - c) * g for n, c in zip((nx, ny, nz), (cx, cy, cz))])
        x, y, here = pr.seen(view, n)
        return x, y, pr.where(beyond > -2 * _HOLE, 0.0, _width(here))

    def keep(nx, ny, nz, detail, cx, cy, cz, mx, my, mz, r):
        fine = pr.how_fine(frame, 2 - 2 * pr._dot((nx, ny, nz), frame.look))
        near = pr._dot((mx, my, mz), frame.e) > frame.edge * r - frame.side * np.sqrt(pr.most(1 - r * r, 0.0))
        return pr.where(pr.where(frame.k > 1 - 1e-9, near, _clear(frame, (mx, my, mz), r, closed)), detail - fine, -1.0)

    return place, keep


def _along_the_pole(lines: Lines) -> Lines:
    """With points on the way to the pole and back that ends a ring round it (`areas.Areas.rings`): a sheet may have the pole, or the latitude where it ends, as an arc. Of such
    a coast some points are always there, since it may lie on that arc itself."""
    if lines.turns is None or not lines.turns.any():
        return lines
    parts, count = [], lines.count.copy()
    for k, (a, b) in enumerate(zip(lines.starts, lines.starts[1:])):
        at = lines.at[a:b]
        if not lines.turns[k]:
            parts.append((at, lines.detail[a:b], lines.whence[a:b]))
            continue
        down, over = np.linspace(0, 1, 24)[1:], np.linspace(0, 1, 240)[1:]
        way = np.concatenate([at[-3] + down[:, None] * (at[-2] - at[-3]), at[-2] + over[:, None] * (at[-1] - at[-2]), at[-1] + down[:-1, None] * (at[0] - at[-1])])
        detail = lines.detail[a:b - 2].copy()
        detail[1:][np.diff(np.floor(at[:-2, 0] / .025)) != 0] = np.inf
        parts.append((np.r_[at[:-2], way], np.r_[detail, np.full(len(way), np.inf)], np.r_[lines.whence[a:b - 2], way]))
        count[k] = len(at) - 2 + len(way)
    return Lines(*(np.concatenate(c) for c in zip(*parts)), np.r_[0, np.cumsum(count)], lines.closed, lines.turns)


def both_rows(lines: Lines, stretch, cuts, middles) -> tuple[np.ndarray, np.ndarray]:
    """What the points of a film with flat maps of both kinds bring: `sheet_rows`', and last whether a line is a sheet's (1), a map's about a point (2) or both's (0)."""
    data, starts = sheet_rows(lines, stretch, cuts)
    other = about_points(lines, middles)
    changed = other.count[:len(lines)] != lines.count  # round a pole, or with more points near the place opposite to a middle
    data = np.c_[data, np.zeros(len(data))]
    data[:starts[len(lines)], -1] = np.repeat(changed, np.diff(starts[:len(lines) + 1]))
    own = np.r_[changed, np.ones(len(other) - len(lines), bool)]  # what it has otherwise
    if not own.any():
        return data.astype(np.float32), starts
    k = np.repeat(own, other.count)
    count = other.count[own]
    one = Lines(other.at[k], other.detail[k], other.whence[k], np.r_[0, np.cumsum(count)], lines.closed, np.zeros(len(count), bool))
    more, _ = sheet_rows(one, stretch, [])
    return np.concatenate([data, np.c_[more, np.full(len(more), 2)]]).astype(np.float32), np.r_[starts, starts[-1] + np.cumsum(count)]


def both_formula(view: pr.Both, frame: pr.Both | None = None, closed: bool = True) -> tuple:
    frame = frame or view
    (sheet, on), (point, near) = sheet_formula(view.sheet, frame.sheet, closed), point_formula(view.point, frame.point, closed)

    def as_point(lon, lat, detail, clon, clat, mid, half, nx, ny, nz, mx, my, mz, r):
        return nx, ny, nz, detail, *pr.direction(clon, clat), mx, my, mz, r

    def place(*row):
        return tuple(pr.where(view.which > 0, b, a) for a, b in zip(sheet(*row[:-1]), point(*as_point(*row[:-1]))))

    def keep(*row):
        *row, kind = row
        return pr.where(frame.which > 0, pr.where((row[6] > 0) & (abs(kind - 1) > .5), near(*as_point(*row)), -1.0), pr.where(kind < 1.5, on(*row), -1.0))

    return place, keep


def sheet_rows(lines: Lines, stretch=None, cuts=None) -> tuple[np.ndarray, np.ndarray]:
    """What the points of a map that is flat at some time bring, and where its lines start: the longitude and latitude, the
    detail, the coarser place's, the middle of the line's longitudes and half their width, the direction on the Earth and the
    cap that holds the line. A line that the sheet's edge may divide is there twice, the second time for what is on the other
    side (its width below 0): one that comes to the meridian opposite any of `cuts`, the middles that the map has at some time, or
    every one if that is None. `stretch`: by how much a flat map makes a latitude larger than it is, so that what it shows large is fine."""
    lines = _along_the_pole(lines)
    spans, count = lines.spans, lines.count
    turns = lines.turns if lines.turns is not None else np.zeros(len(count), bool)
    twice = ~turns
    if cuts is not None:
        twice &= np.any([np.abs(pr.turned(spans[:, 0] - c)) + spans[:, 1] > math.pi - .12 for c in cuts], axis=0)
    caps = np.c_[lines.caps[:, :3], np.cos(np.minimum(lines.caps[:, 3], math.pi))]
    n = ball(lines.at)
    detail = lines.detail if stretch is None else lines.detail * stretch(lines.at)

    def rows(which, sign):
        k = np.repeat(which, count)
        each = count[which]
        return np.c_[lines.at[k], detail[k], lines.whence[k], np.repeat(spans[which, 0], each),
                     sign * np.repeat(np.maximum(spans[which, 1], 1e-6), each), n[k], np.repeat(caps[which], each, axis=0)]

    data = np.concatenate([rows(np.ones(len(count), bool), 1), rows(twice, -1)])
    return _finite(data), np.r_[0, np.cumsum(np.r_[count, count[twice]])]


def sheet_formula(view: pr.View, frame: pr.View | None = None, closed: bool = True) -> tuple:
    frame = frame or view
    whole = view.k > 1 - 1e-9  # a ball: nothing is cut

    def shifted(x, v, mid, half):
        r = pr.turned(mid - v.cut)
        return x - mid + r - pr.where(half < 0, pr.where(r > 0, 2 * math.pi, -2 * math.pi), 0.0)

    def place(lon, lat, detail, clon, clat, mid, half, nx, ny, nz, *_):
        g = _grown(view, detail, pr.how_fine(view, 2 - 2 * pr._dot((nx, ny, nz), view.look)))
        x, y = shifted(clon + (lon - clon) * g, view, mid, half), clat + (lat - clat) * g
        inside = whole | (abs(x) < math.pi)
        px, py, here = pr.seen(view, pr.on_sheet(view, pr.where(inside, x, pr.held(x, -math.pi, math.pi)), y))
        inside = inside & (pr.off_sheet(view.shares, y) < .999)
        return px, py, pr.where(inside, _width(here), 0.0)

    def keep(lon, lat, detail, clon, clat, mid, half, nx, ny, nz, mx, my, mz, r):
        ball_ = frame.k > 1 - 1e-9
        fine = pr.how_fine(frame, 2 - 2 * pr._dot((nx, ny, nz), frame.look))
        # Of a ball, what lies wholly behind it isn't there: what would be drawn runs round the horizon.
        near = pr._dot((mx, my, mz), frame.behind) > frame.edge * r - frame.side * np.sqrt(pr.most(1 - r * r, 0.0))
        # Of a sheet, not what lies round the place opposite, which would close round the disc; the second copy only while
        # the edge divides the line.
        divided = ((half > 0) | (abs(pr.turned(mid - frame.cut)) - half > math.pi)) & _clear(frame, (mx, my, mz), r, closed)
        return pr.where(pr.where(ball_, near & (half > 0), divided), detail - fine, -1.0)

    return place, keep


SIDE, CAP = 240, 60


def sea_rows(flat: bool) -> np.ndarray:
    """The edge of the sea. The horizon's points: each its place on it, from -1 to 1 with 0 at the place of the horizon that is
    nearest to what is looked at. `flat`: before them the sheet's own edge, up its right side, back along its top, down its left side and
    along its foot: for each point which side (1 right, -1 left, else 0), top or foot (1, -1, else 0), and how far along, from -1 to 1
    with 0 where it passes nearest to the place opposite to the eye; the horizon's have 0 for both. Last, how far along the whole edge, for a map about a point."""
    t = (np.arange(2 * SIDE) + .5) / SIDE - 1
    if not flat:
        return t[:, None].astype(np.float32)
    up, over = np.linspace(-1, 1, 2 * SIDE), np.linspace(-1, 1, 2 * CAP)
    n, m = np.zeros(2 * SIDE), np.zeros(2 * CAP)
    rows = np.concatenate([np.c_[n + 1, n, up], np.c_[m, m + 1, -over], np.c_[n - 1, n, -up], np.c_[m, m - 1, over], np.c_[n, n, t]])
    ends = 4 * SIDE + 4 * CAP
    return np.c_[rows, np.r_[(np.arange(ends) + .5) / ends * 2 - 1, t]].astype(np.float32)


def sea_starts(flat: bool) -> np.ndarray:
    return np.array([0, 4 * SIDE + 4 * CAP, 6 * SIDE + 4 * CAP] if flat else [0, 2 * SIDE])


def _along(u, middle, end, near):
    """A way from -`end` to `end` with its points close together about `middle`, the closer the nearer it passes, `near`, to a
    place that its points are seen from: evenly round that place then."""
    c = np.log(2 * end / pr.most(near, 2e-4 * end))
    c = pr.held(c, .7, 9.2)
    f = (np.exp(c * u) - np.exp(-c * u)) / (np.exp(c) - np.exp(-c))
    return middle + pr.where(u > 0, end - middle, end + middle) * f


def sea_formula(view, flat: bool):
    """The sea is what the sheet's edge holds, thrown on the horizon where it is behind the ball. That goes round the disc while
    the sheet doesn't reach the place opposite to the eye. When it does, its edge goes round what isn't there, a hole in the whole disc,
    which then is there too."""
    if isinstance(view, pr.Both):
        a, b = sea_formula(view.sheet, flat), sea_formula(view.point, flat)
        return lambda *row: tuple(pr.where(view.which > 0, q, p) for p, q in zip(a(*row), b(*row)))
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
    ball = view.k > BALL
    x0, lat0, there, step = view.under
    whole = pr.where(ball, 1.0, there)  # whether the whole disc is there

    def edge_about(u):
        """The edge of a map about a point, a circle round it."""
        o, east, north = view.o
        a = view.k * pr.spread(view.shares, pr.reach_of(view.shares))
        t = x0 - _along(u, 0.0, math.pi, abs(a - lat0))
        c, s, ct, st = np.cos(a), np.sin(a), np.cos(t), np.sin(t)
        return [c * p + s * (ct * q + st * r) for p, q, r in zip(o, north, east)]

    def edge_sheet(side, cap, u):
        near = 2 * abs(np.sin(step * (side * math.pi - x0) / 2) * np.cos(lat0))  # round the ball
        lat = pr.where(side != 0, _along(u, pr.held(lat0, -1.55, 1.55), math.pi / 2, near), cap * (math.pi / 2))
        x = pr.where(side != 0, side * math.pi, _along(u, pr.held(x0, -3.1, 3.1), math.pi, 2 * abs(cap * (math.pi / 2) - lat0)))
        a, b = pr.chart(view.shares, x, lat)
        b = view.k * b
        c = np.cos(b)
        t = pr.held(view.k * a / pr.where(abs(c) > 1e-6, c, 1e-6), pr.LAP - math.pi, math.pi - pr.LAP)
        return c * np.sin(t), np.sin(b), c * np.cos(t)

    def edge(side, cap, u, along):
        n = edge_about(along) if view.o else edge_sheet(side, cap, u)
        cs = pr._dot(n, e)
        w = [q - cs * r for q, r in zip(n, e)]  # its way out from the eye's own: exact beside the place opposite too
        by = view.side / np.sqrt(pr.most(pr._dot(w, w), 1e-20))
        a, b, _ = pr.seen(view, [pr.where(cs < view.edge, view.edge * 1.0000001 * r + by * q, m) for m, q, r in zip(n, w, e)])
        p, q = horizon(u)
        round_ = (side == 0) & (cap == 0)
        # What isn't there is all in one point of the horizon.
        p0, q0 = horizon(1.0)
        gone = pr.where(round_, whole < .5, ball)
        return pr.where(gone, p0, pr.where(round_, p, a)), pr.where(gone, q0, pr.where(round_, q, b))

    return edge


BALL = 1 - 5e-5  # bent so much, a sheet is a ball


def _finite(data: np.ndarray) -> np.ndarray:
    return np.minimum(data, 1e6).astype(np.float32)
