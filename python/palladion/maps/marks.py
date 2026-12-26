"""What stands on a map: a place in the frame (`MapPoint`), a way between places (`Route`) and a name (`MapLabel`). Each follows the
one formula the borders follow, so it stays on its town while the globe turns, opens and lies flat."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import MappedPath
from palladion.geometry import Dot
from palladion.mobject.effects import Shadow
from palladion.mobject.layer import Layer
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import Vector, fold
from palladion.text import Text
from palladion.theme import constants as C

from . import outline
from . import projection as pr
from .areas import ball


class MapPoint(Vector):
    """Where a place of a map is in the scene at each moment, a point like any other. `seen` is above 0 where the place can be seen,
    from 1 in the middle of a globe to 0 at its horizon, and below 0 behind it or out of the map's room. `room`, of a land: how far it reaches
    about the point, in the scene's units at each moment, for what is written in it only while it fits (`camera.labels`). `stands`: `seen`
    without the frame, for a large drawing, which the frame's edge cuts by itself."""

    def __new__(cls, components, seen, angle=0.0, room=None, stands=None):
        here = super().__new__(cls, components)
        here.seen, here.angle, here.room = fold(seen), angle, room
        here.stands = here.seen if stands is None else fold(stands)
        return here

    def __array_finalize__(self, of):
        self.seen = self.angle = self.room = self.stands = None


def lifted(v: pr.View, n, height):
    """Where a point `height` radii of the Earth above a place of the ball is in the picture, and how well it is seen
    (`projection.seen`): the ball hides it only where it is beyond the horizon and lower than the way over it."""
    far = 1 + height * v.k
    x, y, z = (pr._dot(row, n) * far + o for row, o in zip(v.m, v.c))
    w = pr.most(1 - z / v.eye, .02)
    cs = pr._dot(n, v.e)
    before = far * cs - v.edge
    eye = 1 / v.edge
    beside = far * np.sqrt(pr.most(1 - cs * cs, 0.0)) * (eye - v.edge) - v.side * (eye - far * cs)
    return x / w, y / w, pr.most(before, where_lifted(height, beside)) / (1 - v.edge)


def where_lifted(height, beside):
    return pr.where(height > 0, beside, -1.0)


def on_map(v, lon, lat, height=0.0):
    """Where a place, or a point above it, is in the picture."""
    if isinstance(v, pr.Both):
        return pr.either(v, lambda one: on_map(one, lon, lat, height))
    if v.o:
        n, beyond = pr.laid(v, pr.direction(lon, lat))
        return _within(lifted(v, n, height), beyond)
    if not v.shares:
        return lifted(v, pr.direction(lon, lat), height)
    return _on_sheet(v, pr.turned(lon - v.cut), lat, height)


def _within(at: tuple, beyond) -> tuple:
    """A point of a map about a point, `beyond` radians farther out than the map goes: there it goes out of sight, within half a degree."""
    x, y, here = at
    return x, y, pr.where(beyond > 1e-6, pr.least(here, .1 - 10 * beyond), here)


def _on_sheet(v, x, lat, height):
    """A point of a sheet, `x` from its middle meridian: one beyond the map's northern or southern end goes out of sight as the map opens."""
    a, b, here = lifted(v, pr.on_sheet(v, x, lat), height)
    off = pr.off_sheet(v.shares, lat)
    return a, b, here if isinstance(off, float) and off == 0 else pr.where(off > .9, pr.least(here, .999 - off), here)


def _chosen(t, limits: list, values: list):
    """The one of `values` between whose limits t is."""
    if len(values) == 1:
        return values[0]
    k = len(values) // 2
    a, b = _chosen(t, limits[:k - 1], values[:k]), _chosen(t, limits[k:], values[k:])
    return a if isinstance(a, float) and isinstance(b, float) and a == b else pr.where(t < limits[k - 1], a, b)


class Way:
    """The great circles through several places, one after another, by the share of the whole way."""

    def __init__(self, places: list[tuple[float, float]], height: float):
        n = ball(np.array(places))
        angles = np.array([math.atan2(float(np.linalg.norm(np.cross(a, b))), float(a @ b)) for a, b in zip(n, n[1:])])
        if (angles < 1e-7).any():
            raise ValueError("a route goes from one place to another, not to the same one")
        if (angles > math.pi - 1e-6).any():
            raise ValueError("between two places on opposite sides of the Earth no way is the shortest: give one on the way")
        self.height, self.length = height, float(angles.sum())
        self.limits = (np.cumsum(angles) / self.length).tolist()
        starts = [0.0, *self.limits[:-1]]
        self.legs, lon = [], places[0][0]
        for a, b, w, t0, t1 in zip(n, n[1:], angles, starts, self.limits):
            # Along the leg: a cos(s) + q sin(s), whose longitude is counted from its start's.
            q = (b - a * math.cos(w)) / math.sin(w)
            c, s = math.cos(lon), math.sin(lon)
            turned = [(c * v[0] + s * v[1], c * v[1] - s * v[0], v[2]) for v in (a, q)]
            self.legs.append((*turned[0], *turned[1], float(w), t0, t1 - t0, float(lon)))
            end = [u * math.cos(w) + v * math.sin(w) for u, v in zip(*turned)]
            lon += math.atan2(end[1], end[0])  # on from there, without a jump at 180 degrees

    def at(self, t) -> tuple:
        """The longitude, the latitude and the height (radii) at a share of the way."""
        ax, ay, az, qx, qy, qz, w, t0, dt, lon = (_chosen(t, self.limits[:-1], [leg[i] for leg in self.legs]) for i in range(10))
        s = (t - t0) / dt
        c, i = np.cos(w * s), np.sin(w * s)
        x, y, z = ax * c + qx * i, ay * c + qy * i, az * c + qz * i
        high = self.height * 4 * s * (1 - s) if self.height else 0.0
        return lon + _angle(y, x), np.arcsin(pr.held(z, -1.0, 1.0)), high

    def rows(self, flat: bool) -> np.ndarray:
        """A route's points by their share of what is drawn of it; on a map that is flat at some time once for every whole turn
        by which a part of it may lie on the sheet, whose edges leave of each what is on it."""
        t = np.linspace(0, 1, max(POINTS, LEG * len(self.legs)))
        turns = [0]
        if flat:
            lon = self.at(t)[0] - self.legs[0][-1]
            turns = sorted(range(math.ceil((-2 * math.pi - lon.max()) / (2 * math.pi)), math.floor((2 * math.pi - lon.min()) / (2 * math.pi)) + 1), key=abs)
        return np.concatenate([np.c_[t, np.full(len(t), turn)] for turn in turns]).astype(np.float32)


def _angle(y, x):
    return X.arctan2(y, x) if isinstance(x, X.Expr) or isinstance(y, X.Expr) else np.arctan2(y, x)


#: How many points a route has, at least, and for each leg of it.
POINTS, LEG = 192, 64


def route_formula(v, way: Way, start, end, placed, inside=None):
    if isinstance(v, pr.Both):
        a, b = (route_formula(one, way, start, end, placed, inside) for one in (v.sheet, v.point))
        return lambda *row: tuple(pr.where(v.which > 0, q, p) for p, q in zip(a(*row), b(*row)))

    def wide(x, y, here):
        return _wide(here) if inside is None else _wide(here) * pr.held(20 * inside(x, y), 0.0, 1.0)

    def place(t, turn):
        lon, lat, high = way.at(start + (end - start) * t)
        if v.o or not v.shares:
            x, y, here = on_map(v, lon, lat, high)
            return *placed(x, y), pr.where(abs(turn) > 0, 0.0, wide(x, y, here))  # one copy: all lie in one place
        first = way.legs[0][-1]
        x = lon - first + pr.turned(first - v.cut) + 2 * math.pi * turn
        on_it = abs(x) < math.pi
        px, py, here = _on_sheet(v, pr.held(x, -math.pi, math.pi), lat, high)
        # Of a ball one copy: all three lie in one place.
        return *placed(px, py), pr.where((v.k > 1 - 1e-9) & (abs(turn) > 0), 0.0, pr.where(on_it, wide(px, py, here), 0.0))
    return place


#: A quarter of a circle in one cubic: how far its middle points lie from its ends.
_QUARTER = .5522847498


def dot_rows(spots: np.ndarray, radii: np.ndarray, times: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The outline of a dot on each place: what each of its points brings is the place, the radius, the time and where on the dot it is."""
    k = _QUARTER
    ring = np.array([(1, 0), (1, k), (k, 1), (0, 1), (-k, 1), (-1, k), (-1, 0), (-1, -k), (-k, -1), (0, -1), (k, -1), (1, -k), (1, 0)], float)
    v = outline.fb.PathVerb
    n = len(spots)
    rows = np.c_[np.repeat(np.c_[spots, radii, times], len(ring), axis=0), np.tile(ring, (n, 1))]
    return np.tile(np.array([v.MoveTo, *[v.CubicTo] * 4, v.Close], np.uint8), n), rows


def dot_formula(v, now, begun, grow: float, first: float, inside=None):
    """Where a dot is and how large: it has grown when its time has come, and goes at the horizon and where the map's room ends."""
    def place(lon, lat, radius, time):
        x, y, here = on_map(v, lon, lat)
        since = pr.most(time - grow, first)  # what comes soon after the first has less time to grow
        t = pr.where(now < time, pr.held((now - since) / pr.most(time - since, 1e-9 * grow), 0.0, 1.0), 1.0) * begun
        size = radius * t * (2 - t) * pr.held(12 * here, 0.0, 1.0)
        return x, y, size if inside is None else pr.held(inside(x, y), 0.0, size)
    return place


def _wide(here):
    return pr.where(here >= 0, pr.least(.55 + 5 * here, 1.0), 0.0)


def route_verbs(rows: np.ndarray) -> np.ndarray:
    starts = np.flatnonzero(np.r_[True, np.diff(rows[:, 1]) != 0])
    return outline.verbs_of(np.r_[starts, len(rows)], False)


#: What holds a name off the ground it stands on, whatever its colour.
HALO = [Shadow(opacity=.55, blur=.05, offset=(0, 0)), Shadow(opacity=.4, blur=.14, offset=(0, 0))]

PAPER = [Shadow(color="#ffffff", opacity=.8, blur=.04, offset=(0, 0)), Shadow(color="#ffffff", opacity=.5, blur=.1, offset=(0, 0))]


class MapPin(Layer):
    """A drawing that stands on a place of a map and goes out of sight with it: `earth.pin("Seoul", P.Star(outer_radius=.1))`. `thing` is what it holds."""

    def __init__(self, point: MapPoint, thing):
        self.thing = thing
        super().__init__(thing)
        self.node.translation = tuple(point)
        self.node.opacity = pr.held(12 * point.stands, 0.0, 1.0)


class MapLabel(Layer):
    """A name on a map: `earth.label("Korea")`, `earth.label("Seoul")`. It goes with its place, and out of sight with it. `text` is its
    words, `dot` the mark of a town."""

    def __init__(self, point: MapPoint, words: str, *, dot: bool, side=C.RIGHT, font_size: float | None = None, color="#ffffff", dot_radius: float = .045,
                 dot_color=None, buff: float = .1, **text):
        self.dot = Dot(radius=dot_radius, color=color if dot_color is None else dot_color) if dot else None
        said = dict(font_size=font_size or (20 if dot else 24), color=color, shadow=HALO) | text
        self.text = Text(words, **said)
        if self.dot is not None:
            self.text.next_to(self.dot, side, buff=buff)
        super().__init__(*([self.dot] if dot else []), self.text)
        self.node.translation = tuple(point)
        self.node.opacity = pr.held(12 * point.seen, 0.0, 1.0)


__all__ = ["MapLabel", "MapPin", "MapPoint"]
