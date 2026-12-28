"""Wakes and rings: the waves that things make as they go through a sea, fall into it or come out of it, and the white water they
leave (`docs/doperpowers/specs/2026-12-28-wakes-and-splashes.md`). A formula of the whole way that a thing has come, which
`wakes.slang` works out in every frame; here is which things there are, and how their way is told."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import nodes as N
from palladion.core.fields import Axis, SampledField
from palladion.core.lighting import _Start, _Unknown
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.mobject.values import is_expr
from palladion.shader import ShaderField, ShaderTexture

SHADERS = Path(__file__).parent / "wakes.slang"
MOST, SCALES, MARKS, HEAD, TILE = 8, 3, 144, 3, 512  # as wakes.slang has them
BAND = 256  # texels a side of a tile of the white water
DENSE = 60.0  # places a second at the least of how a thing went


@dataclass(frozen=True)
class Hull:
    """What of a thing goes through the water, as its script has it at a line: half its size along x and y, where its lower end and
    its upper one are, and which direction of its own lay along x then."""

    half: tuple[float, float]
    low: float
    high: float
    ahead: tuple[float, float, float]


@dataclass(eq=False)
class Goer:
    """A thing that makes waves: its hull, how much it makes, and five numbers that say how it goes: where the water at rest is that
    it goes through, x and y, how deep its lower end lies in it, and which way its length runs."""

    hull: Hull
    much: float
    goes: list = field(default_factory=lambda: [N.Tracker(type_name="Wake") for _ in range(5)])

    def says(self, *numbers) -> None:
        for node, v in zip(self.goes, numbers, strict=True):
            node.value = v, 0.0  # a tracker's number has two parts

    def taken_away(self) -> None:
        self.says(*[0.0] * 5)


def at_start(v) -> float | None:
    """A number as it is when the film begins, None where that isn't known."""
    if is_expr(v):
        try:
            v = _Start().at_start(v)
        except _Unknown:
            return None
    return float(v) if math.isfinite(v) else None


def hull_of(parts: list, extent) -> Hull | None:
    """The hull among the `parts` of a thing, the one that lies widest on the water; `extent(part)`: its least and greatest places."""
    known = [(m, low, high) for m in parts for low, high in [extent(m)] if None not in (*low, *high)]
    if not known:
        return None
    m, low, high = max(known, key=lambda k: (k[2][0] - k[1][0]) * (k[2][1] - k[1][1]))
    return Hull(((high[0] - low[0]) / 2, (high[1] - low[1]) / 2), low[2], high[2], _ahead(m.node))


def _ahead(node) -> tuple[float, float, float]:
    """The direction of `node`'s own that lies along x as it is turned now, by itself and by all that holds it."""
    turned = np.eye(3)
    while node is not None:
        q = node.base("rotation") if "rotation" in type(node).property_names().values() else (0.0, 0.0, 0.0, 1.0)
        q = [at_start(v) for v in q]
        if None in q:
            return 1.0, 0.0, 0.0
        x, y, z, w = q
        turned = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                           [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]) @ turned
        node = node.parent
    return tuple(float(v) for v in turned[0])


def facing(hull: Hull, node, frame=None) -> tuple:
    """Which way the hull's length runs, in the scene or in the space of `frame`: along x and along y, not of length 1."""
    return tuple(sum((node.read_world(4 * j + k, frame=frame) * hull.ahead[j] for j in range(3)), 0.0) for k in (0, 1))


class Wakes:
    """What a sea's sheet and its material read of the things that go through it."""

    def __init__(self, goers: list, frame: int, depth: float, chop: float):
        each = frame / FLICKS_PER_SECOND
        self.count = n = len(goers)
        path = SampledField.followed(each / math.ceil(DENSE * each), dict(place=[g.goes[:3] for g in goers], facing=[g.goes[3:] for g in goers]), type_name="Went")
        bodies = [(*(max(v, .005) for v in g.hull.half), max(g.hull.high - g.hull.low, .005), float(g.much)) for g in goers] + [(0.0,) * 4] * (MOST - n)
        begun = ShaderTexture(SHADERS, "Begun", size=(MOST, 1), place=path.column("place"), bodies=bodies, seconds=X.time())
        wide, rows = HEAD + MARKS, 2 * SCALES * n
        self.way = ShaderField(SHADERS, "Way", x=(0, wide - 1), y=(0, rows - 1), cells=(wide, rows), range=((-1e7,) * 4, (1e7,) * 4), begun=begun,
                               place=path.column("place"), facing=path.column("facing"), bodies=bodies, seconds=X.time())
        sums = ShaderTexture(SHADERS, "Sums", size=(SCALES * TILE, n * TILE), way=self.way, bodies=bodies, depth=depth)
        high = max(b[2] * b[3] for b in bodies) * 1.5 + .05

        def tiles(what: int, most: tuple) -> ShaderField:
            return ShaderField(SHADERS, "Wakes", x=(0, SCALES - 1 / TILE), y=(0, n - 1 / TILE), cells=(SCALES * TILE, n * TILE), range=(tuple(-v for v in most), most),
                               sums=sums, way=self.way, chop=chop, what=what)

        self.moved, self.slopes = tiles(0, (chop * high, chop * high, high, 4.0)), tiles(1, (8.0, 8.0, 4.0, 4.0))
        self.band = ShaderField(SHADERS, "Band", x=(0, SCALES - 1 / BAND), y=(0, n - 1 / BAND), cells=(SCALES * BAND, n * BAND), range=((0.0, 0.0), (1.0, 1.0)),
                                way=self.way, bodies=bodies)

    def lift(self, x, y, cell) -> tuple:
        """How far the water at rest at (x, y) is moved by them, along x, y and up, for a sheet whose points stand `cell` apart there."""
        out = [0.0, 0.0, 0.0]
        for b in range(self.count):
            for s in range(SCALES):
                way = self.way.column
                mx, my, side = (way.at(0.0, 2.0 * (SCALES * b + s), component=k) for k in range(3))
                on = side > 0.0
                side = X.maximum(side, .01)
                u, v = (x - mx) / side, (y - my) / side
                far = X.maximum(X.abs(u), X.abs(v))
                on = X.logical_and(on, X.logical_and(far < .5, cell < .1 * side))
                ends = X.minimum(X.maximum((.5 - far) / .07, 0.0), 1.0)  # what still stands at its sides goes out softly: a wave is wider than a point
                ends = ends * ends * (3.0 - 2.0 * ends)
                u, v = (X.minimum(X.maximum(k, -.5), .5) for k in (u, v))
                m = self.moved(s + .5 + u, b + .5 + v, width=X.minimum(cell / side, .1))
                out = [a + X.where(on, ends * k, 0.0) for a, k in zip(out, m)]
        return tuple(out)

    def told(self) -> dict:
        """What the material is given."""
        return dict(way=self.way, wake_moved=self.moved, wake_slopes=self.slopes, band=self.band, wakes=self.count)


def none() -> dict:
    """The same of a sea that nothing goes through."""
    f = SampledField(Axis(1, 0.0, 1.0), Axis(1, 0.0, 1.0))
    f.constant("four", np.zeros((1, 1, 4), np.float32))
    f.constant("two", np.zeros((1, 1, 2), np.float32))
    return dict(**{k: f.column("four") for k in ("way", "wake_moved", "wake_slopes")}, band=f.column("two"), wakes=0)
