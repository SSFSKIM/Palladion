"""How a place on the Earth gets into the picture: one formula for a globe, a flat map and all that lies between, written with
numpy's functions, so that it is worked out for arrays here and traced for the engine there.

A flat map gives a place two lengths `(a, b)`, in radii of the Earth. It is laid on a ball of radius 1/k that touches it where
it is looked at: `b` runs along a meridian and `a` along a parallel, neither stretched. A globe is the lengths `(x cos y, y)`
at k = 1; as k goes to 0 the ball grows without end and the sheet lies flat. A place beyond the horizon goes to the horizon
along its own great circle, and one beyond the sheet's edge to that edge: a fill then ends there, since what runs along an
edge encloses nothing."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple

import numpy as np

from palladion import expr as X
from palladion.expr import Expr

PI = math.pi
#: The least a sheet is bent: a radius of 20,000 Earths, which no frame shows as other than flat.
FLAT = 5e-5


def where(c, a, b):
    return X.where(c, a, b) if any(isinstance(v, Expr) for v in (c, a, b)) else np.where(c, a, b)


def most(a, b):
    return X.maximum(a, b) if isinstance(a, Expr) or isinstance(b, Expr) else np.maximum(a, b)


def least(a, b):
    return X.minimum(a, b) if isinstance(a, Expr) or isinstance(b, Expr) else np.minimum(a, b)


def held(v, lo, hi):
    return least(most(v, lo), hi)


def turned(v):
    """An angle brought to between -pi and pi."""
    return v - 2 * PI * np.floor(v / (2 * PI) + .5)


# -- flat maps -----------------------------------------------------------------------------------------------------------

def _equirectangular(x, y):
    return x, y


def _mercator(x, y):
    y = held(y, -MERCATOR_ENDS, MERCATOR_ENDS)
    return x, np.log(np.tan(PI / 4 + y / 2))


MERCATOR_ENDS = math.radians(83.7)  # past the northernmost land; it has no end of its own, and near the poles shows nothing but its own stretching


def _equal_earth(x, y):  # Savric, Patterson and Jenny, 2018
    t = np.arcsin(.8660254037844386 * np.sin(y))
    t2 = t * t
    t6 = t2 * t2 * t2
    slope = 1.340264 + 3 * -.081106 * t2 + t6 * (7 * .000893 + 9 * .003796 * t2)
    return x * np.cos(t) / (.8660254037844386 * slope), t * (1.340264 + -.081106 * t2 + t6 * (.000893 + .003796 * t2))


def _natural_earth(x, y):  # Patterson; the polynomial of Savric and others, 2011
    q = y * y
    s = q * q
    return (x * (.8707 - .131979 * q + s * (-.013791 + s * (.003971 * q - .001529 * s))),
            y * (1.007226 + q * (.015085 + s * (-.044475 + .028874 * q - .005916 * s))))


def _winkel_tripel(x, y):
    c = np.cos(y)
    d = np.arccos(held(c * np.cos(x / 2), -1, 1))
    n = where(d > 1e-6, d / most(np.sin(d), 1e-9), 1.0)
    return (x * (2 / PI) + 2 * c * np.sin(x / 2) * n) / 2, (y + np.sin(y) * n) / 2


def _mollweide(x, y):
    """Its angle has no closed form: three steps of Newton's from a start that is right at the equator and the poles."""
    s = PI * np.sin(y)
    q = abs(y) * (2 / PI)
    t = y * (.7854 + q * (.0 + q * (-.05 + .2646 * q)))
    for _ in range(3):
        c = np.cos(2 * t)
        t = t - (2 * t + np.sin(2 * t) - s) / most(2 + 2 * c, 1e-3)
    return x * (2 * math.sqrt(2) / PI) * np.cos(t), math.sqrt(2) * np.sin(t)


FLAT_MAPS: dict[str, Callable] = {
    "equal earth": _equal_earth, "natural earth": _natural_earth, "winkel tripel": _winkel_tripel, "mollweide": _mollweide,
    "mercator": _mercator, "equirectangular": _equirectangular,
}


def globe_sheet(x, y):
    """The sheet that a ball is, peeled off it: a length along each parallel."""
    return x * np.cos(y), y


def known(name: str) -> str:
    """A projection's own name, from what an author wrote."""
    k = " ".join(str(name).lower().replace("_", " ").replace("-", " ").split())
    k = {"plate carree": "equirectangular", "equal area": "equal earth", "web mercator": "mercator", "sphere": "globe",
         "orthographic": "globe"}.get(k, k)
    if k != "globe" and k not in FLAT_MAPS:
        import difflib

        near = difflib.get_close_matches(k, ["globe", *FLAT_MAPS], n=2, cutoff=.4)
        raise ValueError(f"projection={name!r}: " + (f"did you mean {' or '.join(map(repr, near))}? " if near else "") +
                         f"There are 'globe', {', '.join(map(repr, FLAT_MAPS))}")
    return k


def size_of(name: str) -> tuple[float, float]:
    """The width and the height of the whole sheet, in radii."""
    f = FLAT_MAPS[name]
    y = np.linspace(-PI / 2, PI / 2, 721)
    a, b = f(np.full_like(y, PI), y)
    return 2 * float(np.max(a)), float(np.max(b) - np.min(b))


def back(name: str, a: float, b: float) -> tuple[float, float]:
    """The place whose lengths on a flat map are a and b."""
    f = FLAT_MAPS[name]
    p = np.array([held(a / 2, -PI, PI), held(b, -1.4, 1.4)], float)
    want, h = np.array([a, b]), 1e-6
    for _ in range(40):
        at = np.array(f(*p), float)
        j = np.array([(np.array(f(p[0] + h, p[1]), float) - at) / h, (np.array(f(p[0], p[1] + h), float) - at) / h]).T
        if abs(np.linalg.det(j)) < 1e-9:
            break
        step = np.linalg.solve(j, want - at)
        p = np.clip(p + np.clip(step, -.5, .5), [-PI, -1.55], [PI, 1.55])
        if np.abs(step).max() < 1e-12:
            break
    return float(p[0]), float(p[1])


def chart(shares: dict, x, y):
    """Where a place is on the sheet: a mix of flat maps by their shares, and of the ball's own sheet by what is left."""
    left = 1.0
    a = b = 0.0
    for name, w in shares.items():
        fa, fb = FLAT_MAPS[name](x, y)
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
    `fine` is the error, in radii, that is too small to see."""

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


def _dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def view(*, lon, lat, size, tilt, roll, shares: dict, cut, eye: float, half: tuple[float, float], error: float, ball: bool) -> View:
    """The numbers of an instant. `size`: how many scene units a radian is long at the place that is looked at. `ball`: the map is
    a globe all the time, and a direction is the Earth's own (`atlas.ball`); else one of the bent sheet's."""
    k = 1.0
    for w in shares.values():
        k = k - w
    k = most(k, FLAT)
    r = size / k
    if ball:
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
    if not ball:
        look = (np.cos(lat) * np.cos(lon), np.cos(lat) * np.sin(lon), np.sin(lat))
        behind = (e[2] * np.cos(cut) - e[0] * np.sin(cut), e[2] * np.sin(cut) + e[0] * np.cos(cut), e[1])
        opposite, under = _opposite(shares, k, e, cut)
    near, far = ((2 * np.sin(least(w, PI) / 2) / k) ** 2 for w in (reach, to_edge))
    return View(m, c, e, edge, side, look, behind, opposite, near, far, error / size, eye, k, cut, a0, b0, lat, shares, under)


#: Mercator's sheet, bent nearly to a ball, would reach over itself about the poles: it ends so far before its other edge.
LAP = 1e-4


def _opposite(shares: dict, k, e, cut) -> tuple:
    """The Earth's direction of what lies opposite to the eye on a bent sheet, or nothing; and where it lies on the sheet."""
    b = np.arcsin(held(-e[1], -1, 1))
    want = np.arctan2(-e[0], -e[2]) * np.cos(b) / k, b / k
    x, lat = 1.0, held(want[1], -1.5, 1.5)
    if "winkel tripel" not in shares:  # up the sheet's middle, then out along the parallel, which is straight and evenly divided
        for _ in range(4):
            here, on = chart(shares, x, lat)[1], chart(shares, x, lat + .01)[1]
            lat = held(lat + (want[1] - here) * .01 / most(on - here, 1e-4), -1.6, 1.6)
        x = want[0] / most(chart(shares, 1.0, lat)[0], 1e-3)
    else:
        x, lat = held(want[0], -3.0, 3.0), held(want[1], -1.3, 1.3)
        for _ in range(6):
            (p, q), (px, qx), (py, qy) = chart(shares, x, lat), chart(shares, x + .003, lat), chart(shares, x, lat + .003)
            px, qx, py, qy, dp, dq = (px - p) / .003, (qx - q) / .003, (py - p) / .003, (qy - q) / .003, want[0] - p, want[1] - q
            d = px * qy - py * qx
            d = where(abs(d) > 1e-3, d, 1e-3)
            x = held(x + held((dp * qy - dq * py) / d, -1, 1), -3.6, 3.6)
            lat = held(lat + held((dq * px - dp * qx) / d, -.5, .5), -1.6, 1.6)
    step = k * chart(shares, 1.0, lat)[0] / most(np.cos(b), 1e-3)
    there = (abs(x) < PI) & (abs(step * x) < PI - LAP) & (abs(lat) < PI / 2)
    c = np.cos(lat)
    lon = held(x, -PI, PI) + cut
    return (tuple(where(there, w, 0.0) for w in (c * np.cos(lon), c * np.sin(lon), np.sin(lat))),
            (held(x, -4, 4), lat, where(there, 1.0, 0.0), step))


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
