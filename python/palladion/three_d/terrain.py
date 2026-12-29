"""`P.Terrain`: land that water, wind and its own weight have shaped. First the large forms, then rivers that cut in while it rises, from
a coarse lattice to a fine one, then rain, then what stands too steep slides (cpp/eval/src/ground.cpp). What each of them did goes with the
mesh as the colours of its points, and one shader lays rock, scree, soil, grass and snow by it (shader/terrain.slang)."""

from __future__ import annotations

from pathlib import Path
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.field import Field
from palladion.mobject.values import is_expr
from palladion.shader import ShaderMaterial

from .forms import compiled, encoded, noise
from .mesh import Mesh

_SHADER = Path(__file__).parents[1] / "shader" / "terrain.slang"
_MOST = 2048  # cells along the longer side


class _Kind(NamedTuple):
    high: float  # of its longer side, unless said
    rough: float  # the start: how uneven, as a share of the height
    steepest: float  # degrees at which loose ground slides
    river: float  # how long the rivers cut
    drops: float  # of rain, one place in the lattice
    bed: float = 0.0  # layers, as a share of the height
    hard: float = 0.0
    look: dict = {}


_ALPINE = dict(rock="#6d6a66", rock2="#4e4a47", scree="#8a847b", soil="#6b5a45", grass="#55683a", grass2="#7b7a48", top="#eef2f6", wet="#3d3a36",
               green=.75, green_up=.55, green_to=34., snow=.68, snow_to=46., band=.10, layered=.35)
KINDS = {
    "mountains": _Kind(.21, .30, 56, 1.0, .30, look=_ALPINE),
    "hills": _Kind(.09, .7, 26, .45, .25, look=dict(_ALPINE, grass="#5e7a3a", grass2="#8d8a4e", green=1.0, green_up=2.0, green_to=48., snow=9., layered=.1)),
    "canyon": _Kind(.16, .25, 34, .55, .35, .28, .93, look=dict(
        _ALPINE, rock="#a5603c", rock2="#7d4129", scree="#b07a55", soil="#b98a63", grass="#7c7a4c", grass2="#9a8a5a", wet="#8d6a4c", green=.25, green_up=2.0, green_to=20.,
        snow=9., band=.07, layered=.9)),
    "dunes": _Kind(.05, 1.0, 33, 0, 0, look=dict(_ALPINE, rock="#d3a873", rock2="#c39562", scree="#d9b283", soil="#d8b07c", wet="#c99c66", green=0., snow=9., layered=0., rippled=1.0)),
    "island": _Kind(.15, .35, 50, .8, .35, look=dict(_ALPINE, rock="#5c544b", rock2="#443d37", soil="#74603f", grass="#3f6a32", grass2="#6f8440", scree="#8f7e66", shore="#d8c49a",
                                                    green=1.0, green_up=1.2, green_to=43., snow=9., sands=.05)),
}


def _resized(v: np.ndarray, across: int, along: int, off=(0.0, 0.0)) -> np.ndarray:
    """On another lattice; `off`: how many of its own cells beside the place each number is read."""
    x, y = np.meshgrid(np.linspace(0, v.shape[1] - 1, across), np.linspace(0, v.shape[0] - 1, along))
    x, y = np.clip(x + off[0], 0, v.shape[1] - 1), np.clip(y + off[1], 0, v.shape[0] - 1)
    i, j = np.minimum(x.astype(int), v.shape[1] - 2), np.minimum(y.astype(int), v.shape[0] - 2)
    s, t = x - i, y - j
    return (v[j, i] * (1 - s) + v[j, i + 1] * s) * (1 - t) + (v[j + 1, i] * (1 - s) + v[j + 1, i + 1] * s) * t


def _softened(v: np.ndarray) -> np.ndarray:
    for axis in (0, 1):
        p = np.concatenate([np.take(v, [0], axis), v, np.take(v, [-1], axis)], axis)
        n = v.shape[axis]
        v = .25 * np.take(p, np.arange(n), axis) + .5 * np.take(p, np.arange(1, n + 1), axis) + .25 * np.take(p, np.arange(2, n + 2), axis)
    return v


def _over(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


class _Land:
    """One lattice of it: places in shares of its longer side, heights in the same. Water runs on square cells; the shorter side seldom has a
    whole number of them, and the places are drawn to its true length."""

    def __init__(self, wide: float, deep: float, cells: int):
        self.cell = 1 / cells
        self.nx, self.ny = max(8, round(wide * cells)) + 1, max(8, round(deep * cells)) + 1
        self.x, self.y = np.meshgrid(np.linspace(-wide / 2, wide / 2, self.nx), np.linspace(-deep / 2, deep / 2, self.ny))
        self.wide, self.deep = wide, deep

    def noise(self, size, kind="soft", by=(0.0, 0.0), **of) -> np.ndarray:
        """At its places, or beside them. The noise's own lattice lies askew to the land, which would show it otherwise."""
        x, y = self.x + by[0], self.y + by[1]
        return noise(np.stack([.80 * x + .48 * y + 3.7, -.60 * x + .64 * y + 1.3, .60 * y - .28 * x + 5.1], -1), size, kind, **of)

    def to_edge(self, bend: float = 4) -> np.ndarray:
        """How far in from the nearest side, 0 to 1, round at the corners."""
        u, v = 1 - np.abs(self.x) / (self.wide / 2), 1 - np.abs(self.y) / (self.deep / 2)
        k = min(self.wide, self.deep) / 2
        a, b = np.clip(1 - u * self.wide / 2 / k, 0, 1), np.clip(1 - v * self.deep / 2 / k, 0, 1)
        return 1 - np.clip((a**bend + b**bend) ** (1 / bend), 0, 1)

    def of(self, call, *arrays, **_):
        return [np.frombuffer(b).reshape(self.ny, self.nx).copy() for b in call(self.nx, self.ny, self.cell, *(np.ascontiguousarray(a, float).ravel() for a in arrays))]


def _start(kind: str, land: _Land, seed: int, k: _Kind) -> tuple[np.ndarray, np.ndarray]:
    """The land before any water, and how fast each place rises, both about 0 to 1."""
    by = [.09 * land.noise(.45, octaves=3, seed=seed + s) for s in (1, 2)]
    if kind == "mountains":
        edge = land.to_edge() + .10 * land.noise(.3, octaves=3, seed=seed + 7)
        chain = .5 + .5 * land.noise(.42, "soft", by, octaves=3, roughness=.5, seed=seed + 3)
        return k.rough * .5 * land.noise(.22, "soft", by, octaves=6, roughness=.55, seed=seed + 4) * _over(0, .2, edge), (.12 + np.maximum(chain, 0) ** 1.6) * _over(.02, .30, edge)
    if kind == "island":
        off = land.to_edge(2) + .30 * land.noise(.45, "soft", by, octaves=5, roughness=.55, seed=seed + 3)
        body = _over(.14, .8, off)
        return .30 * (_over(-.05, .3, off) - 1) + .25 * body, np.where(off > .17, body * (.3 + .7 * land.noise(.35, "soft", by, octaves=3, seed=seed + 5)), 0)
    if kind == "canyon":
        flat = .86 + .10 * land.noise(.7, "soft", by, octaves=3, seed=seed + 3) + .03 * land.noise(.10, "soft", by, octaves=4, seed=seed + 4)
        # Its river goes from side to side, and one comes to it from the back.
        way, other = land.y + 2.2 * by[1] + .05, land.x + 2.6 * by[0] - .12
        river = np.minimum(_over(0, .09, np.abs(way) + .01), np.where(way > 0, _over(0, .07, np.abs(other) + .012 + .10 * _over(.1, .5, way)), 1))
        return flat * (.02 + .98 * river), np.zeros(flat.shape)
    if kind == "hills":
        return .5 + .5 * land.noise(.42, "soft", by, octaves=5, roughness=.42, seed=seed + 3), np.zeros(land.x.shape)
    raise AssertionError(kind)


def _dunes(land: _Land, seed: int, high: float) -> np.ndarray:
    """Long backs across the wind, which blows along x: a gentle side to it, and a lee as steep as sand lies."""
    out = np.zeros(land.x.shape)
    for size, much, turn, s in ((.23, 1.0, .12, 0), (.085, .28, -.25, 7)):
        bend = size * (1.1 * land.noise(size * 2.2, octaves=2, seed=seed + s + 1) + .30 * land.noise(size * .8, octaves=1, seed=seed + s + 2))
        t = (land.x * np.cos(turn) + land.y * np.sin(turn) + bend) / size + 40
        t = t - np.floor(t)
        crest = .74
        back = np.where(t < crest, _over(0, 1, t / crest) * .55 + .45 * (t / crest) ** 1.4, np.clip(1 - (t - crest) / (1 - crest), 0, 1))
        there = _over(-.55, .45, land.noise((size * 1.6, size * 3.2, 1), octaves=2, seed=seed + s + 3))
        out += much * back * (.25 + .75 * there)
    return out / 1.2 * high


def shaped(kind: str, wide: float, deep: float, high: float, cells: int, rain: float, seed: int, ground=None) -> tuple[_Land, dict]:
    """Heights and what made them, in shares of the longer side. `ground(land)` in place of the kind's own start."""
    k = KINDS[kind]
    tan = float(np.tan(np.radians(k.steepest)))
    levels = [cells]
    while levels[-1] > 90:
        levels.append(levels[-1] // 2)
    h, lift = None, .4  # how fast the land rises: too fast, and all of it is as steep as it can stand
    for turn, count in enumerate(reversed(levels)):
        land = _Land(wide, deep, count)
        finest = count == cells
        if kind == "dunes" and ground is None:
            if not finest:
                continue
            h = _dunes(land, seed, high)
            h, _ = land.of(lambda *a: compiled("ground_slides")(*a, np.full(a[3].shape, tan), 60), h, np.zeros(h.shape))
            break
        own, rise = _start(kind, land, seed, k) if ground is None else (ground(land), np.zeros(land.x.shape))
        if h is None:
            h = own * high
        else:
            # Read a little beside each place: what the coarser lattice laid along its rows goes its own way.
            bend = [_over(0, .05, land.to_edge()) * .9 * land.noise(7 * land.cell, octaves=2, seed=seed + 70 + 2 * turn + s) for s in (0, 1)]
            h = _resized(h, land.nx, land.ny, bend)
            h = _softened(h) if kind in ("hills", "canyon") else .7 * h + .3 * _softened(h)  # their crests stay sharp
            if ground is not None:  # what the coarser lattice could not hold
                h = h + (own - _resized(_resized(own, *before), land.nx, land.ny)) * high
            else:
                h = h + .10 * k.rough * high * .5 ** turn * land.noise(5 * land.cell, octaves=2, seed=seed + 50 + turn) * _over(0, .1, land.to_edge())
        before = (land.nx, land.ny)
        steps = round((110 if turn == 0 else 26 if not finest else 12) * k.river * rain ** .7 * (1 if ground is None else .6))
        if steps:
            time = .05 * .78**turn
            sunk = .25 * k.bed * high * land.noise(.8, octaves=2, seed=seed + 60) if k.bed else np.zeros(h.shape)
            h, area = land.of(lambda *a: compiled("ground_rivers")(*a, steps, time, tan, k.bed * high, k.hard, seed), h, rise * high * lift, sunk)
            if rise.any() and h.max() > 0:  # as high as it was asked to be
                times = high / h.max()
                h, lift = np.where(h > 0, h * times, h), lift * times
    soil = np.zeros(h.shape)
    before = h
    if kind != "dunes" or ground is not None:
        drops = round(k.drops * rain * h.size)
        if drops:
            h, soil = land.of(lambda *a: compiled("ground_rain")(*a, drops, max(40, cells // 8), .25, .25, 1.2, seed + 9), h, soil)
        steep = np.full(h.shape, tan * 1.1) if not k.bed else np.full(h.shape, tan * 6)
        h, soil = land.of(lambda *a: compiled("ground_slides")(*a, steep, 8), h, soil)
    if ground is None:  # as high as it was asked to be, from its lowest to its highest, or from the sea
        low = 0 if kind == "island" else h.min()
        k = high / max(h.max() - low, 1e-12)
        h, soil = (h - low) * k, soil * k
    flow = np.frombuffer(compiled("ground_drains")(land.nx, land.ny, land.cell, np.ascontiguousarray(h.ravel()))).reshape(h.shape)
    return land, dict(height=h, soil=soil, cut=np.maximum(before - h, 0), flow=flow)


def _open(land: _Land, h: np.ndarray) -> np.ndarray:
    """How much of the sky a place has, by how high its neighbourhood stands about it, 0 to 1."""
    out = np.zeros(h.shape)
    for far in (.012, .035, .09):
        r = max(1, round(far / land.cell))
        m = h
        for axis in (0, 1):
            pad = np.concatenate([np.repeat(np.take(m, [0], axis), r + 1, axis), m, np.repeat(np.take(m, [-1], axis), r, axis)], axis)
            c = np.cumsum(pad, axis)
            n = m.shape[axis]
            m = (np.take(c, np.arange(2 * r + 1, 2 * r + 1 + n), axis) - np.take(c, np.arange(n), axis)) / (2 * r + 1)
        out += np.clip((m - h) / (r * land.cell) * 1.6, -.5, .5)
    return np.clip(.62 - .55 * out, 0, 1)


class Terrain(Mesh):
    """`P.Terrain(400, 400, 90)`: land 400 m by 400, 90 from its lowest place, at z = 0, to its highest, about the origin. Its ridges, valleys and river beds come from
    water that ran down it, so that they hang together, as no noise does.

    `kind`: "mountains"; "hills"; "canyon", a high plain of hard and soft layers cut by rivers; "dunes", whose wind blows along x; "island", which has the
    sea at z = 0 and its shore below it. `rain`, 0 to 1, is how long the water has worked: young and rough, or old, all valleys. `seed` is another land of the kind.
    `ground` gives the large forms yourself, and the water works on them: a function of x and y in metres, two arrays, that gives the height, or
    an array of heights, its first row the front.

    `land(x, y)` is how high it lies at a place, `land.point_at(x, y)` that point, of numbers, arrays or values that change, where a thing stands:
    `tree.move_to(land.point_at(20, -5), aligned_edge=P.IN)`, or many by `P.Copies(tree, P.Rows(place=land.point_at(xs, ys)))`.
    What lies on it follows how steep it is, how high, and where water ran: its rock, scree, soil, grass and snow are the fields of its `material`
    (`land.material.animate.set(snow=.3)`), and `color=` or a `material=` of your own replaces them all. `finest` is the size of a cell in metres,
    without it a five hundredth of the longer side; the stones in the foreground are not in it: strew some."""

    def __init__(self, width: float = 100, depth: float = 100, height: float | None = None, kind: str = "mountains", *, rain: float = .7, seed: int = 0, ground=None,
                 finest: float | None = None, color=None, material=None, roughness: float | None = None, **look):
        if kind not in KINDS:
            raise ValueError(f"P.Terrain(kind={kind!r}): one of {', '.join(map(repr, KINDS))}")
        w, d = float(width), float(depth)
        if not (w > 0 and d > 0):
            raise ValueError(f"P.Terrain({width!r}, {depth!r}): metres, above 0")
        if not 0 <= rain <= 1:
            raise ValueError(f"P.Terrain(rain={rain!r}): from 0 to 1")
        long = max(w, d)
        cells = 500 if finest is None else round(long / float(finest)) if finest > 0 else 0
        if not 16 <= cells <= _MOST:
            raise ValueError(f"P.Terrain(finest={finest!r}): from {long / _MOST:.3g} to {long / 16:.3g} metres, so that its longer side has 16 to {_MOST} cells")
        if round(min(w, d) / long * cells) < 8:
            raise ValueError(f"P.Terrain({width!r}, {depth!r}): its shorter side has to be at least 8 cells wide: finest={min(w, d) / 8:.3g} or less" if
                             min(w, d) / long * _MOST >= 8 else f"P.Terrain({width!r}, {depth!r}): a strip this narrow is no land that water can shape: "
                             "a P.ParametricSurface, or a wider one that goes on beyond the picture")
        if roughness is not None and color is None and material is None:
            raise ValueError("P.Terrain(roughness=...) goes with color=: its own look says how rough each thing on it is")
        start = None
        if ground is not None:
            def start(land):
                if callable(ground):
                    h = np.asarray(ground(land.x * long, land.y * long), float)
                    h = np.broadcast_to(h, land.x.shape)
                else:
                    h = np.asarray(ground, float)
                    if h.ndim != 2 or min(h.shape) < 2:
                        raise ValueError("P.Terrain(ground=...): a function of x and y, or an array of heights, rows by columns")
                    h = _resized(h, land.nx, land.ny)
                if not np.isfinite(h).all():
                    raise ValueError("P.Terrain(ground=...): a finite height everywhere")
                return h / long
            high = 1.0
        else:
            high = (KINDS[kind].high * long if height is None else float(height)) / long
            if not high > 0:
                raise ValueError(f"P.Terrain(height={height!r}): metres, above 0")
        land, made = shaped(kind, w / long, d / long, high, cells, float(rain), int(seed), start)
        h = made["height"]
        if ground is not None and height is not None:
            h = h * (float(height) / long / max(np.ptp(h), 1e-12))
        gy, gx = np.gradient(h, land.y[:, 0], land.x[0])
        normals = np.stack([-gx, -gy, np.ones(h.shape)], -1)
        normals /= np.linalg.norm(normals, axis=-1, keepdims=True)
        i = (np.arange(land.ny - 1)[:, None] * land.nx + np.arange(land.nx - 1)).ravel()
        # Each cell in two along the diagonal that bends less, so that no ridge is a saw.
        a, b, c, e = h.ravel()[i], h.ravel()[i + 1], h.ravel()[i + land.nx], h.ravel()[i + land.nx + 1]
        other = (np.abs(b - c) < np.abs(a - e))[:, None]
        self._land = land.x[0] * long, land.y[:, 0] * long, h * long, other.reshape(land.ny - 1, land.nx - 1)
        faces = np.where(np.tile(other, 6), np.stack([i, i + 1, i + land.nx, i + 1, i + land.nx + 1, i + land.nx], 1),
                         np.stack([i, i + 1, i + land.nx + 1, i, i + land.nx + 1, i + land.nx], 1)).reshape(-1, 3)
        flow = np.clip(np.log(made["flow"]) / np.log(max(made["flow"].max(), 2.0)), 0, 1)
        masks = np.stack([flow, _over(0, 1.2 * land.cell, made["soil"]), _open(land, h)], -1).reshape(-1, 3)
        if material is None and color is None:
            tall = max(float(np.ptp(h)), .02) * long  # of what is as good as flat, its layers have a size all the same
            own = {**_LOOK, **KINDS[kind].look}
            own.update(size=long / 9, low=float(h.min() * long) if kind != "island" else 0.0, tall=tall, cell=land.cell * long, draw=(int(seed) * 16) & 0xFFFF)
            material = ShaderMaterial(_SHADER, "Terrain", values=own)
        look = {**(dict(vertex_colors=encoded(masks), material=material) if material is not None else dict(color=color, roughness=.9)),
                **({} if roughness is None else dict(roughness=roughness)), **look}
        Mesh.__init__(self, np.stack([land.x * long, land.y * long, h * long], -1).reshape(-1, 3), faces, normals=normals.reshape(-1, 3), closed=False, **look)

    def __call__(self, x, y):
        """How high it lies at x and y, numbers, arrays or values that change, as it was made; at its side where they are beyond it."""
        xs, ys, h, other = self._land
        live = is_expr(x) or is_expr(y)
        if live:  # the same arithmetic, on heights that are read one by one
            if (stepped := self.__dict__.get("_stepped")) is None:
                stepped = self._stepped = Field(h, y=(float(ys[0]), float(ys[-1])), x=(float(xs[0]), float(xs[-1])), smooth=False)
            least, most, floor, choose = X.minimum, X.maximum, X.floor, X.where
        else:
            x, y = np.asarray(x, float), np.asarray(y, float)
            least, most, floor, choose = np.minimum, np.maximum, np.floor, np.where

        def cell(p, of):
            u = least(most((p - float(of[0])) / float(of[-1] - of[0]) * (len(of) - 1), 0.0), len(of) - 1.0)
            k = least(floor(u), len(of) - 2.0)
            return k, u - k

        (i, s), (j, t) = cell(x, xs), cell(y, ys)
        if live:
            wide, deep = float(xs[1] - xs[0]), float(ys[1] - ys[0])
            a, b, c, e = (stepped(float(xs[0]) + (i + m) * wide, float(ys[0]) + (j + n) * deep) for n in (0, 1) for m in (0, 1))
            other = abs(b - c) < abs(a - e)
        else:
            i, j = i.astype(int), j.astype(int)
            a, b, c, e, other = h[j, i], h[j, i + 1], h[j + 1, i], h[j + 1, i + 1], other[j, i]
        # On the one of the cell's two triangles that is drawn there.
        found = choose(other, choose(s + t <= 1, a + s * (b - a) + t * (c - a), e + (1 - s) * (c - e) + (1 - t) * (b - e)),
                       choose(s >= t, a + s * (b - a) + t * (e - b), a + t * (c - a) + s * (e - c)))
        return found if live or np.ndim(found) else float(found)

    def point_at(self, x, y):
        """The point of the ground at x and y."""
        if is_expr(x) or is_expr(y):
            return x, y, self(x, y)
        return np.stack(np.broadcast_arrays(np.asarray(x, float), np.asarray(y, float), self(x, y)), -1)


_LOOK = dict(shore="#d8c49a", sands=0.0, rippled=0.0)
