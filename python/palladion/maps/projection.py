"""How a place on the Earth gets into the picture: one formula for a globe, a flat map and all that lies between, written with
numpy's functions, so that it is worked out for arrays here and traced for the engine there.

A flat map gives a place two lengths `(a, b)`, in radii of the Earth. It is laid on a ball of radius 1/k that touches it where
it is looked at: `b` runs along a meridian and `a` along a parallel, neither stretched. A globe is the lengths `(x cos y, y)`
at k = 1; as k goes to 0 the ball grows without end and the sheet lies flat. A place beyond the horizon goes to the horizon
along its own great circle, and one beyond the sheet's edge to that edge: a fill then ends there, since what runs along an
edge encloses nothing."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.expr import Expr

from .charts import MAPS, OURS, PI, Projection, held, least, most, where

#: The least a sheet is bent: a radius of 20,000 Earths, which no frame shows as other than flat.
FLAT = 5e-5


def turned(v):
    """An angle brought to between -pi and pi."""
    return v - 2 * PI * np.floor(v / (2 * PI) + .5)


def angle(y, x):
    return X.arctan2(y, x) if isinstance(x, Expr) or isinstance(y, Expr) else np.arctan2(y, x)


def globe_sheet(x, y):
    """The sheet that a ball is, peeled off it: a length along each parallel."""
    return x * np.cos(y), y


def known(said) -> str:
    """A projection's own name, from what an author gave."""
    if isinstance(said, Projection):
        return said.name
    k = " ".join(str(said).lower().replace("_", " ").replace("-", " ").split())
    k = {"plate carree": "equirectangular", "equal area": "equal earth", "web mercator": "mercator", "sphere": "globe", "orthographic": "globe",
         "peters": "gall peters", "equidistant": "azimuthal equidistant", "lambert azimuthal equal area": "azimuthal equal area", "polar": "azimuthal equidistant"}.get(k, k)
    if k != "globe" and k not in OURS:
        import difflib

        near = difflib.get_close_matches(k, ["globe", *OURS], n=2, cutoff=.4)
        raise ValueError(f"projection={said!r}: " + (f"did you mean {' or '.join(map(repr, near))}? " if near else "") +
                         f"There are 'globe', {', '.join(map(repr, OURS))}, and your own, P.Projection(formula)")
    return k


def is_about(name: str) -> bool:
    """Whether a map is one about a point."""
    return name != "globe" and MAPS[name].about


def chart(shares: dict, x, y):
    """Where a place is on the sheet: a mix of flat maps by their shares, and of the ball's own sheet by what is left."""
    left = 1.0
    a = b = 0.0
    for name, w in shares.items():
        fa, fb = MAPS[name](x, y)
        a, b, left = a + w * fa, b + w * fb, left - w
    fa, fb = globe_sheet(x, y)
    return a + left * fa, b + left * fb


# -- the view -------------------------------------------------------------------------------------------------------------

class View(NamedTuple):
    """What the formula reads of an instant. `m` (three rows) and `c` take a direction of the ball to scene units before the
    lens, the eye `eye` units ahead of the picture; `e` is the way from the ball's middle to the eye; a place is seen where
    its direction times `e` is above `edge`; `look` is the Earth's direction that is looked at and `behind` the Earth's direction
    towards the eye when the map is a globe; `opposite` the Earth's direction of the place opposite to the eye on a bent sheet, nothing
    where the sheet doesn't reach round to it; `under` where that place would lie on the sheet: how far from its middle meridian, the
    latitude, whether the sheet reaches it, 1 or 0, and how far a step along the parallel is there, seen from the ball's middle; `near` how far from the first the frame
    reaches, squared, and `far` how far the last place is that it can show, straight through the sheet, in radii of the Earth;
    `fine` is the error, in radii, that is too small to see. `o`, of a map about a point: that point's direction, and two across it, east and north."""

    m: tuple
    c: tuple
    e: tuple
    edge: object
    side: object
    look: tuple
    behind: tuple
    opposite: tuple
    near: object
    far: object
    fine: object
    eye: float
    k: object = 1.0
    cut: object = 0.0
    a0: object = 0.0
    b0: object = 0.0
    lat: object = 0.0
    shares: dict = {}
    under: tuple = (0.0, 0.0, 1.0, 1.0)
    out: float = 5.0
    o: tuple = ()


def direction(lon, lat) -> tuple:
    c = np.cos(lat)
    return c * np.cos(lon), c * np.sin(lon), np.sin(lat)


def across(lon, lat) -> tuple:
    """East and north at a place. At a pole north is away from the meridian `lon`, so that this one lies below."""
    c, s = np.cos(lon), np.sin(lon)
    return (-s, c, 0.0), (-np.sin(lat) * c, -np.sin(lat) * s, np.cos(lat))


class Both(NamedTuple):
    """The view of a film that has flat maps of both kinds, one after the other: as a sheet, as a map about a point, and above 0 when it is the second."""

    sheet: View
    point: View
    which: object


def either(v: Both, f) -> tuple:
    """What `f` gives of the view that holds."""
    return tuple(where(v.which > 0, b, a) for a, b in zip(f(v.sheet), f(v.point)))


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def view(*, lon, lat, size, tilt, roll, shares: dict, cut, eye: float, half: tuple[float, float], error: float, ball: bool, about: tuple | None = None) -> View:
    """The numbers of an instant. `size`: how many scene units a radian is long at the place that is looked at. `ball`: the map is
    a globe all the time, and a direction is the Earth's own (`areas.ball`); else one of the bent sheet's. `about`: the middle, longitude and latitude, of a map about a
    point, whose directions are the Earth's own as they lie on the ball that it is bent to (`laid`)."""
    k = 1.0
    for w in shares.values():
        k = k - w
    k = most(k, FLAT)
    r = size / k
    middle = ()
    if about is not None:
        a0 = b0 = 0.0
        o = direction(*about)
        middle = (o, *across(*about))
        n0, east, north = _carried(shares, k, middle, lon, lat)
    elif ball:
        a0 = b0 = 0.0
        t, b = lon, lat  # the Earth's own axes: x towards 0 degrees
        n0 = (np.cos(b) * np.cos(t), np.cos(b) * np.sin(t), np.sin(b))
        east = (-np.sin(t), np.cos(t), 0.0)
        north = (-np.sin(b) * np.cos(t), -np.sin(b) * np.sin(t), np.cos(b))
    else:
        a0, b0 = chart(shares, turned(lon - cut), lat)
        b = k * b0
        t = k * a0 / np.cos(b)
        n0 = (np.cos(b) * np.sin(t), np.sin(b), np.cos(b) * np.cos(t))
        east = (np.cos(t), 0.0, -np.sin(t))
        north = (-np.sin(b) * np.sin(t), np.cos(b), -np.sin(b) * np.cos(t))
    cr, sr, ct, st = np.cos(roll), np.sin(roll), np.cos(tilt), np.sin(tilt)
    right = [cr * u + sr * v for u, v in zip(east, north)]
    ahead = [cr * v - sr * u for u, v in zip(east, north)]
    up = [ct * v + st * n for v, n in zip(ahead, n0)]
    back_ = [ct * n - st * v for v, n in zip(ahead, n0)]
    m = tuple(tuple(r * v for v in row) for row in (right, up, back_))
    # The point that stands still as the view leans: the middle of a ball that is seen whole, the ground of one seen near.
    q = held((3 * half[1] / r - 1) / 2, 0, 1)
    c = (0.0, -(1 - q) * r * st, -(1 - q) * r * ct - q * r)
    to = (-c[0], -c[1], eye - c[2])
    d = np.sqrt(_dot(to, to))
    rows = (right, up, back_)
    e = tuple(_dot(to, [row[j] for row in rows]) / d for j in range(3))
    edge = r / d
    side = np.sqrt(most(1 - edge * edge, 1e-12))
    # How far from the place looked at the frame reaches, somewhat more than it does: along the ground where its corner's
    # way meets it, and as far as the horizon where that passes over it.
    corner = math.atan(math.hypot(*half) / eye)
    leans = abs(tilt) + corner
    ground = 1.35 * eye * math.sin(corner) / most(np.cos(least(leans, 1.5)), .05)
    to_edge = np.arccos(held(edge, -1, 1)) + np.arccos(held(_dot(e, n0), -1, 1))
    reach = where((leans > 1.3) | (ground / r > to_edge), to_edge, ground / r)
    look, behind, opposite, under = n0, e, tuple(-w for w in e), (0.0, 0.0, 1.0, 1.0)
    if about is not None:
        look = direction(lon, lat)
        opposite, under = _opposite_about(shares, k, middle, e)
    elif not ball:
        look = (np.cos(lat) * np.cos(lon), np.cos(lat) * np.sin(lon), np.sin(lat))
        behind = (e[2] * np.cos(cut) - e[0] * np.sin(cut), e[2] * np.sin(cut) + e[0] * np.cos(cut), e[1])
        opposite, under = _opposite(shares, k, e, cut)
    near, far = ((2 * np.sin(least(w, PI) / 2) / k) ** 2 for w in (reach, to_edge))
    return View(m, c, e, edge, side, look, behind, opposite, near, far, error / size, eye, k, cut, a0, b0, lat, shares, under, o=middle)


# -- a map about a point --------------------------------------------------------------------------------------------------

def spread(shares: dict, c):
    """How far from the middle a place is drawn that is `c` radians away: a mix of maps by their shares, and of the ball by what is left."""
    left, r = 1.0, 0.0
    for name, w in shares.items():
        r, left = r + w * MAPS[name].at(c), left - w
    return r + left * c


def reach_of(shares: dict):
    """How far such a map goes: the ball all round, and as it opens less and less, to the map's own end."""
    less = laid_ = 0.0
    for name, w in shares.items():
        less, laid_ = less + w * (PI - MAPS[name].ends[1]), laid_ + w
    return PI - less * least(3.0, 1 / most(laid_, 1e-6))


def off_sheet(shares: dict, lat):
    """How much of the sheet ends before a latitude: 0, there it is on it, to 1, it lies beyond the end of every map that the sheet is."""
    out = 0.0
    for name, w in shares.items():
        lo, hi = MAPS[name].ends
        if lo > -PI / 2 + 1e-6 or hi < PI / 2 - 1e-6:
            out = out + where((lat < lo - 1e-6) | (lat > hi + 1e-6), w, 0.0)
    return out


def _from(o: tuple, n) -> tuple:
    """How far a direction is from the middle `o`, its cosine and sine, and the way there, a direction across `o`."""
    cs = _dot(n, o)
    v = [a - cs * b for a, b in zip(n, o)]
    s = np.sqrt(_dot(v, v))
    return angle(s, cs), cs, s, [a / most(s, 1e-12) for a in v]


def laid(v: View, n) -> list:
    """Where the direction of a place comes to lie on the ball that a map about a point is bent to; and how much farther than the map goes it is."""
    c, _, _, u = _from(v.o[0], n)
    end = reach_of(v.shares)
    a = v.k * spread(v.shares, least(c, end))
    return [np.cos(a) * p + np.sin(a) * q for p, q in zip(v.o[0], u)], c - end


def facing(shares: dict, middle: tuple, lon, lat) -> tuple:
    """Of a place on a map about a point: how far from the middle it is drawn, which way from there, east of north, and by how much the view turns, so that
    up is north on the globe and the sheet's own on the flat map. (On the sheet every place has the middle's up, carried there along the great circle.)"""
    o, east, north = middle
    n = direction(lon, lat)
    c, cs, s, u = _from(o, n)
    way = angle(_dot(u, east), _dot(u, north))
    _, up = across(lon, lat)
    e, t = (_carry(w, o, u, cs, s) for w in (east, north))
    left = 1.0
    for w in shares.values():
        left = left - w
    return spread(shares, least(c, reach_of(shares))), way, left * angle(_dot(up, e), _dot(up, t))


def place_from(o: tuple, way: float, c: float) -> tuple[float, float]:
    """The place `c` radians away from another, longitude and latitude, in a direction east of north."""
    p, east, north = (np.array(v, float) for v in (direction(*o), *across(*o)))
    n = math.cos(c) * p + math.sin(c) * (math.sin(way) * east + math.cos(way) * north)
    return math.atan2(n[1], n[0]), math.asin(held(n[2], -1, 1))


def _carry(w, o, u, cs, s) -> list:
    """A direction across `o`, carried along the way `u` by the angle whose cosine and sine are given."""
    by = _dot(w, u)
    return [a + by * ((cs - 1) * b - s * c) for a, b, c in zip(w, u, o)]


def _carried(shares: dict, k, middle: tuple, lon, lat) -> tuple:
    """Where the place that is looked at lies on the bent ball, and right and up there."""
    o, east, north = middle
    r, way, turn = facing(shares, middle, lon, lat)
    a, cw, sw, ct, st = k * r, np.cos(way), np.sin(way), np.cos(turn), np.sin(turn)
    u = [sw * p + cw * q for p, q in zip(east, north)]
    cs, s = np.cos(a), np.sin(a)
    e, t = (_carry(w, o, u, cs, s) for w in (east, north))
    return (tuple(cs * p + s * q for p, q in zip(o, u)), tuple(ct * p - st * q for p, q in zip(e, t)), tuple(ct * q + st * p for p, q in zip(e, t)))


def _opposite_about(shares: dict, k, middle: tuple, e) -> tuple:
    """As `_opposite`, of a map about a point: there the first two of `under` are the way to that place from the middle, and how far it is there."""
    o, east, north = middle
    away, _, _, u = _from(o, [-a for a in e])
    end = reach_of(shares)
    c, want = least(away, end), away / k
    for _ in range(6):
        c = held(c + (want - spread(shares, c)) * .002 / most(spread(shares, c + .002) - spread(shares, c), 1e-4), 0.0, end - .002)
    there = k * spread(shares, end) > away
    return tuple(where(there, np.cos(c) * p + np.sin(c) * q, 0.0) for p, q in zip(o, u)), (angle(_dot(u, east), _dot(u, north)), away, where(there, 1.0, 0.0), 1.0)


#: Mercator's sheet, bent nearly to a ball, would reach over itself about the poles: it ends so far before its other edge.
LAP = 1e-4


def _opposite(shares: dict, k, e, cut) -> tuple:
    """The Earth's direction of what lies opposite to the eye on a bent sheet, or nothing; and where it lies on the sheet."""
    b = np.arcsin(held(-e[1], -1, 1))
    want = np.arctan2(-e[0], -e[2]) * np.cos(b) / k, b / k
    x, lat, found = 1.0, held(want[1], -1.5, 1.5), 0.0
    if all(MAPS[n].straight for n in shares):  # up the sheet's middle, then out along the parallel, which is straight and evenly divided
        for _ in range(4):
            here, on = chart(shares, x, lat)[1], chart(shares, x, lat + .01)[1]
            lat = held(lat + (want[1] - here) * .01 / most(on - here, 1e-4), -1.6, 1.6)
        x = want[0] / most(chart(shares, 1.0, lat)[0], 1e-3)
    else:
        x, lat = x0, lat0 = held(want[0], -3.0, 3.0), held(want[1], -1.3, 1.3)
        for name, w in shares.items():
            if name not in OURS:
                p, q = MAPS[name].begin(*want)
                x, lat = x + w * (p - x0), lat + w * (q - lat0)
        for _ in range(6):
            (p, q), (px, qx), (py, qy) = chart(shares, x, lat), chart(shares, x + .003, lat), chart(shares, x, lat + .003)
            px, qx, py, qy, dp, dq = (px - p) / .003, (qx - q) / .003, (py - p) / .003, (qy - q) / .003, want[0] - p, want[1] - q
            d = px * qy - py * qx
            d = where(abs(d) > 1e-3, d, 1e-3)
            x = held(x + held((dp * qy - dq * py) / d, -1, 1), -3.6, 3.6)
            lat = held(lat + held((dq * px - dp * qx) / d, -.5, .5), -1.6, 1.6)
        p, q = chart(shares, x, lat)
        found = abs(want[0] - p) + abs(want[1] - q)
    step = k * chart(shares, 1.0, lat)[0] / most(np.cos(b), 1e-3)
    there = (abs(x) < PI) & (abs(step * x) < PI - LAP) & (abs(lat) < PI / 2) & (found < .02)
    c = np.cos(lat)
    lon = held(x, -PI, PI) + cut
    return (tuple(where(there, w, 0.0) for w in (c * np.cos(lon), c * np.sin(lon), np.sin(lat))),
            # Far from the sheet it is nowhere: the edge's points lie evenly then (`outline.sea_formula`).
            tuple(where(found > .3, a, b) for a, b in ((0.0, held(x, -4, 4)), (0.0, lat))) + (where(there, 1.0, 0.0), where(found > .3, 1.0, step)))


def placed(v: View, lon, lat):
    """The direction of a place on the view's ball."""
    if v.o:
        return laid(v, direction(lon, lat))[0]
    return direction(lon, lat) if not v.shares else on_sheet(v, turned(lon - v.cut), lat)


def seen(v: View, n):
    """Where a direction of the ball is in the picture: x, y and how much it faces the eye, from 1 in the middle to 0 at the
    horizon. One beyond the horizon has less than 0 and goes on out of the disc, up to `v.out` times its radius for the
    place opposite, so that what joins two such places stays out of it; with 0 it is put on the horizon."""
    cs = _dot(n, v.e)
    here = cs >= v.edge
    f = v.side / np.sqrt(most(1 - cs * cs, 1e-14))
    g = v.edge - cs * f
    n = [where(here, a, a * f + b * g) for a, b in zip(n, v.e)]
    x, y, z = (_dot(row, n) + o for row, o in zip(v.m, v.c))
    w = most(1 - z / v.eye, .02)
    x, y = x / w, y / w
    if v.out:
        mx, my = middle(v)
        more = 1 + least(6 * most(v.edge - cs, 0.0), v.out)
        x, y = mx + (x - mx) * more, my + (y - my) * more
    return x, y, (cs - v.edge) / (1 - v.edge)


def middle(v: View) -> tuple:
    """The middle of the disc in the picture."""
    x, y, z = (_dot(row, [v.edge * a for a in v.e]) + o for row, o in zip(v.m, v.c))
    w = most(1 - z / v.eye, .02)
    return x / w, y / w


def how_fine(v: View, away):
    """The error that is too small to see at a place, `away` being how far it is from the one looked at, squared: more, beyond
    the frame, the farther it is, and more yet behind the horizon."""
    return v.fine * most(1.0, least(away, v.far) / v.near) * (1 + 8 * most(away - v.far, 0.0))


def on_sheet(v: View, x, y):
    """The direction, on the bent sheet's ball, of a place `x` from the sheet's middle meridian."""
    a, b = chart(v.shares, x, y)
    b = v.k * b
    c = np.cos(b)
    t = v.k * a / where(abs(c) > 1e-6, c, 1e-6)
    return c * np.sin(t), np.sin(b), c * np.cos(t)
