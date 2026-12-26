"""Where a map looks: what an author says of it (`Aim`), the numbers of the formula that come of it (`numbers`), and the way
from one view to another (`ways`)."""

from __future__ import annotations

import functools
import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X

from . import projection as pr
from .areas import Areas, ball

PI = math.pi
#: How far the eye is from the picture, in the frame's units: the scene camera's own.
EYE = 20.0
#: The error that is too small to see, in the frame's units: half a pixel where a frame is 1080 high.
ERROR = .0035
#: How much of the room a country fills that is looked at.
FILLS = .84
#: A town is looked at with so much round it, in radii of the Earth: 450 km to each side.
ROUND = .07

#: Places that are looked at by a frame of their own: what lies far out of it would make them small.
FRAMES = {
    "Europe": (-11, 41, 35, 71), "Asia": (28, 146, -10, 56), "North America": (-166, -54, 8, 74), "Oceania": (111, 180, -47, 1),
    "Northern Europe": (-24, 32, 50, 71), "Eastern Europe": (14, 41, 42, 58), "Middle East": (25, 63, 12, 43),
    "Polynesia": (165, 215, -30, 25), "Micronesia": (130, 178, -4, 21),
}

def share(name: str) -> str:
    """The number that says how much of a flat map there is in the one that is shown."""
    return "to " + name


def flats(view: dict) -> list[str]:
    """The flat maps that the numbers of a view tell the shares of."""
    return [k[3:] for k in view if k.startswith("to ")]


def shares_of(view: dict, about: bool | None = None) -> dict:
    """How much there is of each flat map, or of each of one kind, in a view."""
    return {n: view[share(n)] for n in flats(view) if about is None or pr.is_about(n) == about}


def middle_of(view: dict) -> tuple:
    """The place in the middle of a map about a point."""
    return view["about lon"], view["about lat"]


@dataclass(frozen=True)
class Aim:
    """What an author said of a view. `places`: the longitudes and latitudes (radians) of what is looked at, None for the whole
    world; `room`: the left, bottom, right and top of where the map stands, None for the whole frame."""

    projection: str = "globe"
    places: np.ndarray | None = None
    zoom: float | None = None
    tilt: float = 0.0
    roll: float = 0.0
    turn: object = 0.0
    middle: float = 0.0
    about: tuple = (0.0, PI / 2)  # the middle of a map about a point
    radius: float | None = None
    room: tuple | None = None
    frame: tuple = (128 / 9, 8.0)
    size: float | None = None  # of a radian there, where it is to be this

    @property
    def flat(self) -> bool:
        return self.projection != "globe"

    @property
    def round(self) -> bool:
        """Whether it is a map about a point."""
        return pr.is_about(self.projection)

    @property
    def whole(self) -> bool:
        """Whether the whole of the map is shown: a globe that no zoom is said for is seen whole, turned to what is looked at."""
        return self.places is None or (self.zoom is None and not self.flat)


def globe_size(radius: float) -> float:
    """How long a radian is in the middle of a globe that is seen `radius` large."""
    return (radius * radius + radius * math.hypot(radius, EYE)) / EYE


def _room(aim: Aim) -> tuple[float, float, float, float]:
    """The middle and the size of what a view fills."""
    if aim.room is None:
        return 0.0, 0.0, *aim.frame
    x0, y0, x1, y1 = aim.room
    return (x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0


@functools.lru_cache(maxsize=64)
def _whole_flat(name: str, wide: float, high: float) -> float:
    left, low, right, top = pr.MAPS[name].box
    return min(wide / (right - left), high / (top - low))


def whole_size(aim: Aim) -> float:
    _, _, w, h = _room(aim)
    if not aim.flat:
        return globe_size(aim.radius if aim.radius is not None else 3.0 if aim.room is None else min(w, h) / 2)
    margin = 1.0 if aim.room is None else 0.0
    return _whole_flat(aim.projection, w - margin, h - margin)


def picture(aim: Aim, lon: float, lat: float, size: float, at: np.ndarray, flat: float) -> tuple:
    """Where places are in the picture, from the map's middle, and which of them are seen. `flat`: how much there is of the flat
    map in it."""
    v = pr.view(lon=lon, lat=lat, size=size, tilt=aim.tilt, roll=aim.roll, shares={aim.projection: flat} if flat else {}, cut=aim.middle,
                eye=EYE, half=(aim.frame[0] / 2, aim.frame[1] / 2), error=ERROR, ball=not flat, about=aim.about if aim.round and flat else None)._replace(out=0)
    return pr.seen(v, pr.placed(v, *at.T))


#: A flat map keeps its own shapes up to so many times the size at which the whole is seen, and from so many times on shows every
#: land as it is from above: no projection of the world is true to a land far from its middle. (After Jenny, "Adaptive composite map
#: projections", 2012.) Mercator's has the shapes of small lands, and stays.
OWN, TRUE = 1.4, 4.0


def keeps_shape(name: str) -> bool:
    """Whether a map stays itself however near one comes. One about a point does: what it says is how far a place is from there;
    and one of an author's own, which may be made for the part that is looked at, as a cone is."""
    return name in ("globe", "mercator") or name not in pr.OURS or pr.is_about(name)


def own_share(size, whole: float, frame: tuple):
    """How much there is of a flat map in what is shown of it at a size. The ball that comes for it is never so small that a
    frame shows its horizon."""
    share = pr.held((TRUE - size / whole) / (TRUE - OWN), 0.0, 1.0)
    return pr.most(share, 1 - size / (1.6 * math.hypot(*frame) / 2))


def numbers(aim: Aim) -> dict[str, float]:
    """The numbers of the formula for a view."""
    cx, cy, w, h = _room(aim)
    out = dict(tilt=float(aim.tilt), roll=float(aim.roll), turn=aim.turn, cut=float(aim.middle), x=cx, y=cy, wide=w, high=h)
    out |= {"about lon": float(aim.about[0]), "about lat": float(aim.about[1])}
    if aim.flat:
        out[share(aim.projection)] = 1.0
    whole = whole_size(aim)
    zoom = 1.0 if aim.zoom is None else float(aim.zoom)
    out["whole"] = whole
    if aim.places is None:
        if aim.round:
            return out | dict(lon=float(aim.about[0]), lat=float(aim.about[1]), size=whole * zoom)
        x, lat = pr.MAPS[aim.projection].centre if aim.flat else (0.0, math.radians(20))
        return out | dict(lon=float(aim.middle + x), lat=lat, size=whole * zoom)
    at = aim.places
    c = ball(at)
    c = c.min(0) + c.max(0)
    lon, lat = math.atan2(c[1], c[0]), math.atan2(c[2], math.hypot(c[0], c[1]))
    if aim.whole:
        return out | dict(lon=lon, lat=lat, size=whole)
    size, flat = whole * 2, 1.0 if aim.flat else 0.0
    for turn in range(24):  # what is looked at comes into the middle, and fills the room
        if aim.flat and not keeps_shape(aim.projection) and 4 <= turn < 16:
            flat = float(own_share(size * zoom, whole, aim.frame))
        x, y, _here = picture(aim, lon, lat, size, at, flat)
        a, b = (x.min() + x.max()) / 2, (y.min() + y.max()) / 2
        cr, sr = math.cos(aim.roll), math.sin(aim.roll)
        a, b = cr * a - sr * b, (sr * a + cr * b) / max(math.cos(aim.tilt), .3)
        if aim.round:
            far, way, _ = pr.facing({aim.projection: 1.0}, (pr.direction(*aim.about), *pr.across(*aim.about)), lon, lat)
            p, q = far * math.sin(way) + a / size, far * math.cos(way) + b / size
            lon, lat = pr.place_from(aim.about, math.atan2(p, q), float(pr.MAPS[aim.projection].away(math.hypot(p, q))))
        elif flat == 1:
            p, q = pr.chart({aim.projection: 1.0}, pr.turned(lon - aim.middle), lat)
            lon, lat = pr.MAPS[aim.projection].back(float(p + a / size), float(q + b / size))
            lon += aim.middle
        else:
            lat = float(np.clip(lat + b / size, -1.5, 1.5))
            lon += float(np.clip(a / (size * max(math.cos(lat), .1)), -.5, .5))
        k = min(FILLS * w / max(np.ptp(x), 1e-9), FILLS * h / max(np.ptp(y), 1e-9))
        size = max(size * min(max(k, .25), 4.0), whole)
        if aim.size is not None:
            size = aim.size / zoom
    if aim.flat:
        out[share(aim.projection)] = flat
    return out | dict(lon=float(pr.turned(lon)), lat=float(lat), size=float(size * zoom))


def places_of(atlas: Areas, codes, frame: str | None = None) -> np.ndarray:
    """What is looked at of countries: each one's main land with what lies about it, so that a far island doesn't make it small."""
    if frame in FRAMES:
        w, e, s, n = np.radians(FRAMES[frame])
        x, y = np.meshgrid(np.linspace(w, e, 9), np.linspace(s, n, 7))
        return np.stack([x.ravel(), y.ravel()], axis=1)
    out = []
    for code in codes:
        r = atlas.rings(code)
        caps = r.caps
        x, y = r.at.T
        nx, ny = np.roll(r.at, -1, axis=0).T
        nx[r.starts[1:] - 1], ny[r.starts[1:] - 1] = x[r.starts[:-1]], y[r.starts[:-1]]
        size = np.abs(np.add.reduceat((nx - x) * (np.sin(y) + np.sin(ny)) / 2, r.starts[:-1]))
        k = int(np.where(r.turns, 1e9, size).argmax())
        away = np.arccos(np.clip(caps[:, :3] @ caps[k, :3], -1, 1))
        near = np.repeat(away < 1.6 * caps[k, 3], r.count)
        coarse = near & (r.detail > min(.004, caps[k, 3] / 10))
        out.append(r.at[coarse if coarse.sum() > 8 else near])
    return np.concatenate(out)


def round_place(lon: float, lat: float) -> np.ndarray:
    t = np.linspace(0, 2 * PI, 12, endpoint=False)
    return np.stack([lon + ROUND * np.cos(t) / max(math.cos(lat), .1), lat + ROUND * np.sin(t)], axis=1)


# -- on the way ---------------------------------------------------------------------------------------------------------

ABOUT = "about lon", "about lat"


def _asinh(v):
    return pr.where(v < 0, -1.0, 1.0) * np.log(abs(v) + np.sqrt(v * v + 1))


def through_globe(start: dict, to: dict, before: str, after: str) -> bool:
    """Whether a play has to go through the globe: between a sheet and a map about a point, or two of these about different points."""
    if "globe" in (before, after) or not (pr.is_about(before) or pr.is_about(after)):
        return False
    return pr.is_about(before) != pr.is_about(after) or any(abs(start[n] - to[n]) > 1e-9 for n in ABOUT)


def followed(way) -> tuple:
    """The longitude and the latitude of a view that goes along `way` (`marks.Way`), each a function of the share of it: it takes the corners
    at the places on it in a curve."""
    count, wide = 257, .03
    t = np.linspace(0, 1, count)
    near = np.linspace(-3 * wide, 3 * wide, 41)
    weight = np.exp(-(near / wide) ** 2 / 2)
    ends = [np.array(way.at(e)[:2], float) for e in (0.0, 1.0)]

    def beyond(s):  # what is before its beginning goes on from there as straight
        inside = np.stack([np.asarray(v, float) for v in way.at(np.where(s < 0, -s, np.where(s > 1, 2 - s, s)))[:2]])
        return np.where(s < 0, 2 * ends[0][:, None] - inside, np.where(s > 1, 2 * ends[1][:, None] - inside, inside))

    rows = [(beyond(np.clip(s + near, -1, 2)) * weight).sum(1) / weight.sum() for s in t]
    out = []
    for row in np.transpose(rows):
        table = X.SampledTable(0.0, 1.0, row.tolist())
        out.append(lambda r, row=row, table=table: np.interp(r, t, row) if not isinstance(r, X.Expr) else X.sampled(table, r))
    return tuple(out)


def _edge(v: dict):
    """How far out in the picture the edge of a map about a point lies, or of the ball as it opens into one, in lengths of a radian where the map is looked at."""
    shares = {n: w for n, w in shares_of(v).items() if pr.is_about(n)}
    k = 1.0
    for w in shares.values():
        k = k - w
    k = pr.most(k, pr.FLAT)
    return np.sin(pr.least(k * pr.spread(shares, pr.reach_of(shares)), PI / 2)) / k


def _steady(a: dict, b: dict, frame_high: float):
    """By what the size is more, on the way from a to b, so that the disc between them grows or shrinks evenly: it would open far beyond both. `share`: of the way, `v`:
    the numbers there. A view so near that the disc's edge is out of the frame keeps the size of what it shows."""
    e = _edge(a), _edge(b)
    seen = pr.most(a["size"] * e[0], b["size"] * e[1]) / frame_high
    much = pr.held((.9 - seen) / .3, 0, 1)
    return lambda share, v: np.exp(much * (np.log(e[0]) * (1 - share) + np.log(e[1]) * share - np.log(_edge(v))))


def ways(start: dict, to: dict, before: str, after: str, frame: tuple, along=None, through: bool = False) -> dict:
    """For each number a function of the share of the way: a long flight goes up and comes down as far as its length asks, on
    the path of van Wijk and Nuij, which a viewer sees move at one speed; the edge of a flat map opens behind the globe. `before` and
    `after`: the projections. `through`: it goes through the globe (`through_globe`). With `along`, a way over the Earth, it goes along that at an even height."""
    frame_high, names = frame[1], flats(to)  # as they are now: a later play adds to them
    flat0, flat1 = (n != "globe" and not pr.is_about(n) for n in (before, after))
    l0, l1 = start["lon"] - start["turn"], to["lon"] - to["turn"]
    x0 = pr.turned(l0 - start["cut"]) if flat0 else 0.0
    x1 = pr.turned(l1 - to["cut"]) if flat1 else 0.0
    far = x1 - x0 + pr.turned(to["cut"] - start["cut"]) if flat0 and flat1 else pr.turned(l1 - l0)
    up = to["lat"] - start["lat"]
    u = pr.most(np.sqrt((far * np.cos(start["lat"] + up / 2)) ** 2 + up * up), 1e-4)
    w0, w1 = frame_high / start["size"], frame_high / to["size"]
    top = pr.most(pr.most(w0, w1), frame_high / globe_size(3 * frame_high / 8))
    z = np.sqrt(pr.most(top * top - w0 * w0, 0.0)) + np.sqrt(pr.most(top * top - w1 * w1, 0.0))
    q = pr.least(pr.most(z / u, 1e-3), 2.0)
    r0 = -_asinh((w1 * w1 - w0 * w0 + q * q * u * u) / (2 * w0 * q * u))
    r1 = -_asinh((w1 * w1 - w0 * w0 - q * q * u * u) / (2 * w1 * q * u))

    def hyp(a):
        return (np.exp(a) + np.exp(-a)) / 2, (np.exp(a) - np.exp(-a)) / 2

    c0, s0 = hyp(r0)

    def gone(r):
        c, s = hyp(r0 + (r1 - r0) * r)
        return pr.least(pr.most(w0 / (q * u) * (c0 * s / c - s0), 0.0), 1.0)

    def line(name):
        return lambda r: start[name] + (to[name] - start[name]) * r

    turn = line("turn")

    def ahead(r):
        return l0 + far * gone(r)

    def cut(r):
        g = gone(r) if flat0 and flat1 else r
        return ahead(r) - (x0 + (x1 - x0) * g)

    def size(r):
        return start["size"] * hyp(r0 + (r1 - r0) * r)[0] / c0

    if along is not None:
        lon, lat = followed(along)
        off = pr.turned(l0 - lon(0.0)), start["lat"] - lat(0.0), pr.turned(l1 - lon(1.0)), to["lat"] - lat(1.0)

        def over(r):  # from what was looked at before to the way
            s = pr.least(r / .4, 1.0)
            return s * s * (3 - 2 * s)

        def ahead(r):
            return lon(r) + off[0] + (off[2] - off[0]) * over(r)

        def size(r):
            return start["size"] * np.exp(np.log(to["size"] / start["size"]) * r)

    def own(name):
        """The share of a flat map that stays the map: what its size asks at every moment."""
        whole = line("whole")
        off0, off1 = start[name] - own_share(start["size"], start["whole"], frame), to[name] - own_share(to["size"], to["whole"], frame)
        return lambda r: own_share(size(r), whole(r), frame) + off0 + (off1 - off0) * r

    out = {n: line(n) for n in to}
    if before == after and not keeps_shape(after):
        out[share(after)] = own(share(after))
    if along is not None:
        return out | dict(lon=lambda r: ahead(r) + turn(r), lat=lambda r: lat(r) + off[1] + (off[3] - off[1]) * over(r), size=size)
    out |= dict(lon=lambda r: ahead(r) + turn(r), lat=lambda r: start["lat"] + up * gone(r), cut=cut, size=size)
    if (round0 := pr.is_about(before)) | (round1 := pr.is_about(after)):
        if through:
            def closes(r):
                t = pr.held(1 - 2 * r, 0, 1)
                return t * t * (3 - 2 * t)

            for n in names:
                out[share(n)] = lambda r, n=share(n): start[n] * closes(r) + to[n] * closes(1 - r)
            larger = np.log(pr.most(size(.5), globe_size(.34 * frame_high)) / size(.5))

            def between(r):  # the globe between them stands as large in the frame as a globe does
                return size(r) * np.exp(larger * (1 - closes(r) - closes(1 - r)))

            middle_ = {share(n): 0.0 for n in names} | {"size": between(.5)}
            first, last = _steady(start, middle_, frame_high) if round0 else None, _steady(middle_, to, frame_high) if round1 else None

            def even(r):
                v = {share(n): out[share(n)](r) for n in names}
                a = first(pr.least(2 * r, 1.0), v) if round0 else 1.0
                return between(r) * pr.where(r < .5, a, last(pr.most(2 * r - 1, 0.0), v) if round1 else 1.0)

            out["size"] = even
            half = {n: (lambda r, n=n: pr.where(r < .5, start[n], to[n])) for n in ABOUT}
        else:
            half = {n: (lambda r, v=(to if round1 else start)[n]: v + 0 * r) for n in ABOUT}
            if before != after:
                steady = _steady(start, to, frame_high)
                out["size"] = lambda r: size(r) * steady(r, {share(n): out[share(n)](r) for n in names})
        out |= half
    return out


# -- how fine the film asks its data to be --------------------------------------------------------------------------------

CELL = 2  # degrees
_BANDS = 180 // CELL


def finest(views: list[dict], frame: tuple) -> np.ndarray:
    """For each cell of `CELL` degrees, by latitude and longitude, the smallest error that any of these views could show there."""
    lon = np.radians(np.arange(2 * _BANDS) * CELL - 180 + CELL / 2)
    lat = np.radians(np.arange(_BANDS) * CELL - 90 + CELL / 2)
    x, y = np.meshgrid(lon, lat)
    n = ball(np.stack([x, y], axis=-1))
    out = np.full(x.shape, np.inf)
    for v in views:
        turning = not isinstance(v["turn"], (int, float))
        k = max(1 - sum(shares_of(v).values()), pr.FLAT)
        w = pr.view(lon=v["lon"] - (0 if turning else v["turn"]), lat=v["lat"], size=v["size"], tilt=v["tilt"], roll=v["roll"],
                    shares={"equal earth": 1 - k} if k < 1 else {}, cut=0.0, eye=EYE, half=(frame[0] / 2, frame[1] / 2), error=ERROR, ball=k == 1)
        here = pr.how_fine(w, 2 - 2 * (n @ np.array(w.look)))
        if turning:  # it may look at any longitude
            here = np.broadcast_to(here.min(axis=1, keepdims=True), here.shape)
        out = np.minimum(out, here)
    wide = np.pad(out, ((1, 1), (0, 0)), mode="edge")
    wide = np.minimum(np.minimum(wide[:-2], wide[2:]), wide[1:-1])
    return np.minimum(np.minimum(np.roll(wide, 1, axis=1), np.roll(wide, -1, axis=1)), wide)


def at_equator(view: dict) -> float:
    """How long a radian is at the equator of what a view shows, in the middle of its width, as a share of `size`."""
    h, shares = 1e-3, shares_of(view)
    each = {n: 1.0 if pr.is_about(n) else math.sqrt(float(pr.MAPS[n](h, 0.0)[0]) * float(pr.MAPS[n](0.0, h)[1] - pr.MAPS[n](0.0, 0.0)[1])) / h for n in shares}
    return 1 - sum(shares.values()) + sum(w * each[n] for n, w in shares.items())


def finest_seen(views: list[dict]) -> float:
    """How much of the Earth, in radians, is as wide as a pixel of a frame 2160 high, in the nearest of these views."""
    return 8 / 2160 / max(float(v["size"]) for v in views)


def at_places(cells: np.ndarray, at: np.ndarray) -> np.ndarray:
    row = np.clip((np.degrees(at[:, 1]) + 90) / CELL, 0, _BANDS - 1).astype(int)
    return cells[row, np.floor((np.degrees(at[:, 0]) + 180) / CELL).astype(int) % (2 * _BANDS)]


def sampled(start: dict, to: dict, before: str, after: str, frame: tuple, along=None, count: int = 40) -> list[dict]:
    """The views of a way from one to another."""
    if not all(isinstance(v, (int, float)) for d in (start, to) for v in d.values()):
        return [start, to]
    along = ways({k: np.float64(v) for k, v in start.items()}, to, before, after, frame, along, through_globe(start, to, before, after))
    return [{k: float(f(r)) for k, f in along.items()} for r in np.linspace(0, 1, count)]


def stretch(names, middles=()) -> object:
    """How much larger than on the Earth any of these flat maps draws what lies at a place, along a line or across it. `middles`: of those about a point."""
    sheets, round_ = ([pr.MAPS[n].larger for n in names if pr.is_about(n) == b] for b in (False, True))

    def most(at: np.ndarray) -> np.ndarray:
        out = np.ones(len(at))
        for f in sheets:
            out = np.maximum(out, f(at[:, 1]))
        if round_ and len(at):
            n = ball(at)
            for o in middles:
                c = np.arccos(np.clip(n @ np.array(pr.direction(*o)), -1, 1))
                for f in round_:
                    out = np.maximum(out, f(c))
        return out

    return most
