"""Ropes: `P.Rope`, a row of short rods that hold together, drawn as one skin that bends with them."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.core import Group as GroupNode
from palladion.core import Surface, bakes, rigs
from palladion.mobject import at_line
from palladion.mobject.collection import Group
from palladion.mobject.frame import map_points
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.rows import Rows

from . import tubes
from .coloring import surface_look
from .copies import Copies
from .joints import _amount, _in_scene, _own, _place, _stands
from .solids import _refuse


@dataclass(frozen=True)
class _Kind:
    """What a rope is made of: kilograms a cubic metre as it is laid, friction, how much of the elasticity E of a bend a rope of solid stuff would have
    that is as thick (newtons a square metre), strands, turns of the strands along one thickness, colour, roughness, metalness."""

    density: float
    friction: float
    stiff: float
    strands: int
    lay: float
    color: str
    roughness: float
    metalness: float = 0.


KINDS = {
    "hemp": _Kind(900, .6, 4e6, 3, 3.2, "#b08d57", .95),
    "cotton": _Kind(800, .6, 1.5e6, 3, 3.2, "#e9e2d3", .95),
    "nylon": _Kind(900, .4, 2.5e6, 3, 3.6, "#e8ecef", .5),
    "cable": _Kind(4800, .35, 1.2e9, 6, 6.5, "#9aa0a6", .35, .9),
    "rubber": _Kind(1100, .9, 4e6, 0, 1., "#26282b", .6),
}


_EASES = .7  # of a pull: what bounces on a rope comes to rest within a few times


class Rope(Group):
    """A rope that hangs, swings, lies over things and pulls: `P.Rope((0, 0, 3), (0, 0, 1.2), ties=(True, bucket))`, worked out as part of
    `P.Loose(rope, bucket, touches=...)`.

    It goes from the first place to the last. With `length`, longer than the way between two places, it hangs through between them as a rope of
    that length does; through more places it goes smoothly, and is as long as that. `ties` say what holds its two ends: True, the place where
    each is; a thing, which it then pulls, a loose one or one that the loose ones touch; None, nothing.

    `radius` is half its thickness. `kind` is hemp, cotton, nylon, cable (of steel wires) or rubber, which says what it weighs, how stiffly it
    bends, how it grips and how it looks; `strands` how many it is laid of, 0 for a smooth one. `stiff` is how many times as stiffly as its kind
    it bends. What hangs on it later holds on with `P.Hinge(lantern, rope, at=...)`.

    It may be moved, turned and sized before it is loose, by itself or in a group: twice as large it is twice as long and as thick."""

    def __init__(self, *places, ties=(True, True), length: float | None = None, radius: float = .01, kind: str = "hemp", strands: int | None = None, color=None,
                 roughness: float | None = None, metalness: float | None = None, stiff: float = 1., key: str | None = None):
        if kind not in KINDS:
            _refuse(f"P.Rope(kind={kind!r}): {', '.join(KINDS)}")
        if len(places) < 2:
            _refuse("P.Rope(places): from one place to another, P.Rope((0, 0, 3), (0, 0, 1)), and through others between them")
        K, p = KINDS[kind], np.array([_place(q, "Rope", "places") for q in places])
        r, stiff = _amount(radius, "Rope", "radius"), _amount(stiff, "Rope", "stiff")
        strands = K.strands if strands is None else strands
        if isinstance(strands, bool) or not isinstance(strands, int) or not (strands == 0 or 2 <= strands <= 12):
            _refuse(f"P.Rope(strands={strands!r}): 0, or from 2 to 12")
        if not isinstance(ties, (tuple, list)) or len(ties) != 2 or not all(t is None or isinstance(t, (bool, Mobject)) for t in ties):
            _refuse(f"P.Rope(ties={ties!r}): for its first end and its last True, a thing or None")
        way = float(np.linalg.norm(p[-1] - p[0]))
        if length is not None and len(p) > 2:
            _refuse("P.Rope(length=...): of a rope between two places. Through more places it is as long as its way")
        long = way if length is None else _amount(length, "Rope", "length")
        if len(p) == 2 and long < way * (1 - 1e-6):
            _refuse(f"P.Rope(length={length!r}): its ends are {way:.4g} m apart")
        curve = None if len(p) == 2 else tubes.bent(p, False, 1e-3)[0]
        if curve is not None:
            long = float(np.linalg.norm(np.diff(curve, axis=0), axis=1).sum())
        if not r > 0 or not long > 8 * r:
            _refuse(f"P.Rope(radius={radius!r}): a rope of {long:.4g} m is several times as long as it is thick")
        n = int(np.clip(round(long / (5 * r)), 4, 240))
        knots = _along(curve, n) if curve is not None else p[0] + np.linspace(0, 1, n + 1)[:, None] * (p[1] - p[0]) if long < way * (1 + 1e-6) else _hangs(p[0], p[1], long, n)
        self._ties, self._strands, self._lay, self._stiff = tuple(None if t is False else t for t in ties), strands, K.lay, stiff * K.stiff
        self.stuff = (K.density, K.friction, .1, 1e-3)

        # Its rods, and how each stands: along z, turned about it as little as may be from one to the next.
        d = np.diff(knots, axis=0)
        d /= np.linalg.norm(d, axis=1, keepdims=True)
        x = tubes.frames((knots[1:] + knots[:-1]) / 2, d)
        rows = self._lies(knots, np.stack([x, np.cross(d, x), d], -1), r)
        look = Surface(**dict(zip(("positions", "indices"), _rod(r, self._c / 2), strict=True)), normals="smooth", type_name="Rod")
        look.visible = False
        self.rods = _Rods(_Rod(look), rows)

        # The skin that is drawn, and the rig that bends it: a joint a rod.
        program, skin, mesh, rest = self._bends()
        starts = np.concatenate([rows.table.columns[k].values for k in (0, 1)], 1)
        rig = rigs.Rig(program, dict(enumerate(starts[:, [0, 1, 2, 6, 3, 4, 5]].reshape(-1).tolist())), (), key="rig")
        drawn = rigs.BentSurface(rigs.Bent(rig, 0, skin, mesh, 0), mesh=rest, uvs=np.zeros(2 * len(rest[0]) // 3), shuts=True, type_name="Mesh")
        surface_look(drawn, "Rope", material=None, color=color, default=K.color, roughness=K.roughness if roughness is None else roughness, metalness=K.metalness if metalness is None else metalness)
        self._rig, self._skin = rig, drawn
        super().__init__(self.rods, _Drawn(GroupNode(rig, drawn, key=key, type_name="Rope"), self._reaches()))

    def _lies(self, knots: np.ndarray, turns: np.ndarray, r: float) -> Rows:
        """It goes by these places, each of its rods turned so. Gives where its rods stand."""
        c = float(np.linalg.norm(np.diff(knots, axis=0), axis=1).mean())
        self.length, self.radius, self._knots, self._turns, self._c = c * len(turns), r, knots, turns, c
        # How stiffly it bends: E I over a rod's length, which three ties beside its middle make of how stiffly they pull (sim/stiff.cpp, joints_of).
        mass = self.stuff[0] * math.pi * r * r * c
        pulls = 2.5 * 3000**2 * mass / 8 * (1 - _EASES)
        bends = self._stiff * math.pi / 4 * r**4 / c
        self._aside = min(math.sqrt(2 * bends / pulls), c)
        return Rows(place=(knots[1:] + knots[:-1]) / 2, turn=_quaternions(turns))

    def _reaches(self) -> np.ndarray:
        return (self._knots[:, None] + self.radius * np.array([[x, y, z] for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)])).reshape(-1, 3)

    def _bends(self) -> tuple:
        n = len(self._turns)
        return _program(n, self._c), *_skin(n, self._c, self.radius, self._strands, self._lay)

    def _settle(self) -> None:
        """Where it was moved, turned and sized to since it was made becomes where it lies, in the space that its rods and its skin are both drawn in."""
        rods, drawn = self.rods.node, self._submobjects[1].node
        state = at_line.script()
        at = _stands(rods)
        for m in self._submobjects:
            for n in (m.node, m.node if state is None else state.state(m).node):
                there = None if at is None else _stands(n)
                if there is None or any(np.abs(a - b).max() > 1e-9 * max(1, np.abs(b).max()) for a, b in zip(there, at, strict=True)):
                    _refuse(f"P.Loose({self!r}): a play or a value has moved the rope, or a part of it, before this line. Make it loose first, held, and let it go when it should fall")
        L, t = at
        size = abs(float(np.linalg.det(L))) ** (1 / 3)
        if not size > 0 or np.abs(L @ L.T - size**2 * np.eye(3)).max() > 1e-9 * size**2 or np.linalg.det(L) < 0:
            _refuse(f"P.Loose({self!r}): the rope is stretched, skewed or mirrored. Size it the same every way, or make it of other places")
        if (L != np.eye(3)).any() or t.any():
            rows = self._lies(self._knots @ L.T + t, L / size @ self._turns, self.radius * size)
        else:
            rows = Rows(place=self.rods.rows.table.columns[0].values, turn=self.rods.rows.table.columns[1].values)
        self.rods.rows, rods.table, self._submobjects[1]._reach = rows, rows.table, self._reaches()  # a copy's are its own
        if size != 1:
            look = self.rods.submobjects[0].node
            look.mesh = (look.mesh[0] * size, *look.mesh[1:])
            self._rig.program, skin, mesh, self._skin.mesh = self._bends()
            self._skin.bent = replace(self._skin.bent, skin=skin, mesh=mesh)
        for n in (rods, drawn):
            n.translation, n.rotation, n.angle, n.skew, n.scale = (0., 0., 0.), (0., 0., 0., 1.), 0., (0., 0., 0.), (1., 1., 1.)

    def _rod_table(self):
        """What follows a rod reads this table. Its identity holds when Loose replaces the rods' own table, and
        absorbs into them the turn, size and place of the whole rope."""
        from palladion.core import Table

        if "_carried" not in vars(self):
            self._carried = Table(len(self.rods))
            self._tell_rod_table()
        return self._carried

    def _tell_rod_table(self):
        t, node = self._carried, self.rods.node
        t.columns = ()
        for name, width in (("place", 3), ("turn", 4)):
            t.formula(name, tuple(node.table.cell(node.by[name], j, row=t.row()) for j in range(width)))
        t.formula("step", self._c)

    def _follow(self) -> None:
        """From now on it is where its rods are."""
        if "_carried" in vars(self):
            self._tell_rod_table()
        table = self.rods.rows.table
        name = self.rods.node.by
        self._rig.values = {7 * i + k: X.lift(v) for i in range(len(self._turns))
                            for k, v in enumerate([*(table.cell(name["place"], j, row=i) for j in range(3)), *(table.cell(name["turn"], j, row=i) for j in (3, 0, 1, 2))])}

    def _held_at(self, places: np.ndarray) -> tuple:
        """The rod that is nearest to some places of the scene: its node, its row, and where they are in its own space."""
        places = _own(self.rods.node.parent, places)
        at, a, d = places.mean(0), self._knots[:-1], np.diff(self._knots, axis=0)
        s = np.clip(((at - a) * d).sum(1) / (d * d).sum(1), 0, 1)
        i = int(np.argmin(np.linalg.norm(a + s[:, None] * d - at, axis=1)))
        return self.rods.node, i, (places - (self._knots[i] + self._knots[i + 1]) / 2) @ self._turns[i]

    def _half_way(self) -> np.ndarray:
        """The place of the scene that is as far along it from either end."""
        n = len(self._knots) - 1
        return _in_scene(self.rods.node.parent, (self._knots[[n // 2]] + self._knots[[(n + 1) // 2]]) / 2)[0]

    def _joints(self, tied: dict) -> list[bakes.Joint]:
        """What holds its rods to each other and its ends to what they are tied to. `tied`: by the id of a thing, what the run knows it by."""
        n, h, node = len(self._turns), self._c / 2, self.rods.node
        a = 2 * math.pi * np.arange(3) / 3
        ring = np.stack([self._aside * np.cos(a), self._aside * np.sin(a)], 1)
        places = np.concatenate([ring, np.full((3, 1), h), ring, np.full((3, 1), -h)], 1)
        out = [bakes.Joint(node, node, places, slows=3., eases=_EASES, a_row=i, b_row=i + 1) for i in range(n - 1)]
        held = []
        for tie, row, at, own in ((self._ties[0], 0, self._knots[:1], -h), (self._ties[1], n - 1, self._knots[-1:], h)):
            if tie is None:
                continue
            b = None if tie is True else tied[id(tie)]
            other, other_row, there = None, None, at
            if isinstance(b, Rope):
                other, other_row, there = b._held_at(_in_scene(node.parent, at))
            elif b is not None:
                other, there = b.node, _own(b.node, _in_scene(node.parent, at))
            out.append(bakes.Joint(node, other, np.array([[0, 0, own, *there[0]]]), eases=_EASES, a_row=row, b_row=other_row))
            if not isinstance(b, Rope):
                held.append((b, there[0]))
        if len(held) == 2:  # so that something heavy hangs from it no lower than it is long
            (a, at), (b, to) = held if held[0][0] is not None and held[0][0].node.__dict__.get("loose") is not None else held[::-1]
            if a is not None and a.node.__dict__.get("loose") is not None and a is not b:
                out.append(bakes.Joint(a.node, None if b is None else b.node, np.array([[*at, *to]]), slack=self.length, eases=_EASES, meets=True))
        return out


class _Rods(Copies):
    """The skin alone gives the rope its box. Its unseen rods contribute no point, not even the origin."""

    def _shaped(self) -> bool:
        return False

    def _reduce_across_dimension(self, take_min: bool, dim: int, skip: frozenset = frozenset()):
        return None


class _Rod(Owner):
    """What each rod is to the others: nothing of it is seen."""

    _Z_UP = True


class _Drawn(Mobject):
    """The rope as it is seen."""

    _Z_UP = True

    def __init__(self, node, reach: np.ndarray):
        super().__init__(node)
        self._reach = reach  # places that are as far out as any of it, as it begins

    def _point_groups(self, anchors: bool) -> list:
        return map_points(self.node, self._reach, None)


def _quaternions(R: np.ndarray) -> np.ndarray:
    """x, y, z, w of turns, by whichever of the four is the largest."""
    m = lambda i, j: R[:, i, j]  # noqa: E731
    t = np.stack([m(0, 0) - m(1, 1) - m(2, 2), m(1, 1) - m(0, 0) - m(2, 2), m(2, 2) - m(0, 0) - m(1, 1), m(0, 0) + m(1, 1) + m(2, 2)], 1)
    yz, zx, xy = m(2, 1) - m(1, 2), m(0, 2) - m(2, 0), m(1, 0) - m(0, 1)
    a, b, c = m(0, 1) + m(1, 0), m(0, 2) + m(2, 0), m(1, 2) + m(2, 1)
    q = np.stack([np.stack([1 + t[:, 0], a, b, yz], 1), np.stack([a, 1 + t[:, 1], c, zx], 1), np.stack([b, c, 1 + t[:, 2], xy], 1), np.stack([yz, zx, xy, 1 + t[:, 3]], 1)], 1)
    q = q[np.arange(len(q)), t.argmax(1)]
    return q / np.linalg.norm(q, axis=1, keepdims=True)


def _along(curve: np.ndarray, n: int) -> np.ndarray:
    """Places on a line of straight pieces from its first to its last, n steps of one length as the crow flies."""
    length = np.r_[0, np.cumsum(np.linalg.norm(np.diff(curve, axis=0), axis=1))]

    def walk(c: float):
        out, i, at = [curve[0]], 0, curve[0]
        for _ in range(n):
            while i + 1 < len(curve) and np.linalg.norm(curve[i + 1] - at) < c:
                i += 1
            if i + 1 == len(curve):
                return None, c * (n - len(out) + 1)  # it came to the end early
            a, d = curve[i], curve[i + 1] - curve[i]
            e, dd = a - at, float(d @ d)
            b = float(e @ d)
            s = (-b + math.sqrt(max(b * b - dd * (float(e @ e) - c * c), 0))) / dd
            at = a + min(max(s, 0), 1) * d
            out.append(at)
        return np.array(out), 0

    low, high = 0., length[-1] / n * (1 + 1e-9)
    for _ in range(60):
        c = (low + high) / 2
        if walk(c)[0] is None:
            high = c
        else:
            low = c
    out = walk(low)[0]
    out[-1] = curve[-1]
    return out


def _hangs(a: np.ndarray, b: np.ndarray, length: float, n: int) -> np.ndarray:
    """The knots of n even links between two places, as they hang at rest: each link's slope is that of the one before and one part more."""
    way, high = b[:2] - a[:2], float(b[2] - a[2])
    across, c, i = float(np.linalg.norm(way)), length / n, np.arange(n) + .5
    if across < 1e-3 * length:
        _refuse("P.Rope(length=...): its ends lie above each other, and it would hang into itself: name places that it goes through instead")

    def links(b_, a_):
        s = (i - a_) / b_
        w = 1 / np.sqrt(1 + s * s)
        return c * w, c * w * s

    def lowest(b_):  # where it is level, so that its ends are as far above each other as they are
        lo, hi = -n - 60 * b_ * n, 2 * n + 60 * b_ * n
        for _ in range(90):
            m = (lo + hi) / 2
            lo, hi = (m, hi) if links(b_, m)[1].sum() > high else (lo, m)
        return (lo + hi) / 2

    lo, hi = 1e-7, 1e7
    for _ in range(90):
        m = math.sqrt(lo * hi)
        lo, hi = (m, hi) if links(m, lowest(m))[0].sum() < across else (lo, m)
    x, z = links(m, lowest(m))
    if abs(x.sum() - across) > 1e-10 * length:
        x, z = _loops(across, high, c, n)
    out = np.concatenate([np.r_[0, np.cumsum(x)][:, None] * way / across, np.r_[0, np.cumsum(z)][:, None]], 1) + a
    if np.abs(out[-1] - b).max() > 1e-6 * c:
        _refuse(f"P.Rope(length={length!r}): its ends are {across:.4g} m apart, too near for it to hang through between them. Name places that it goes through instead")
    out[-1] = b
    return out


def _loops(across: float, high: float, c: float, n: int) -> tuple[np.ndarray, np.ndarray]:
    """Where the ends are nearer to each other than a link is long, one of them would lie level below, wider than that: the links then turn round below by
    a little more than from straight down to straight up, so that both sides lean in to the ends."""
    i = np.arange(n) + .5

    def links(over: float, a: float):
        turn = (1 + over) * np.arctan((i - a) / .5)
        return c * np.cos(turn), c * np.sin(turn)

    def lowest(over: float) -> float:
        lo, hi = -2. * n, 3. * n
        for _ in range(90):
            m = (lo + hi) / 2
            lo, hi = (m, hi) if links(over, m)[1].sum() > high else (lo, m)
        return (lo + hi) / 2

    lo, hi = 0., .5
    for _ in range(90):
        m = (lo + hi) / 2
        lo, hi = (m, hi) if links(m, lowest(m))[0].sum() > across else (lo, m)
    return links(m, lowest(m))


def _rings(radii: np.ndarray, heights: np.ndarray, sides: int, turned=0.) -> tuple:
    """A closed skin of rings about z, from below, each `radii` (rings x sides) wide and `turned` by an angle, between two tips."""
    a = 2 * math.pi * np.arange(sides) / sides + turned
    points = np.stack([radii * np.cos(a), radii * np.sin(a), np.broadcast_to(heights[:, None], radii.shape)], -1).reshape(-1, 3)
    k, m = np.arange(sides), len(heights)
    nxt = (k + 1) % sides
    base = (np.arange(m - 1) * sides)[:, None]
    walls = np.concatenate([np.stack([base + k, base + nxt, base + sides + nxt], -1), np.stack([base + k, base + sides + nxt, base + sides + k], -1)], 1).reshape(-1, 3)
    below, above = len(points), len(points) + 1
    lids = np.concatenate([np.stack([np.full(sides, below), nxt, k], 1), np.stack([np.full(sides, above), (m - 1) * sides + k, (m - 1) * sides + nxt], 1)])
    return points, np.concatenate([walls, lids])


def _rod(r: float, h: float) -> tuple:
    """A round-ended rod along z, by its corners: what the engine tells by its two numbers."""
    up = math.pi / 2 * (np.arange(6) + .5) / 6
    radii, z = np.r_[r * np.sin(up), r * np.sin(up[::-1])], np.r_[-h - r * np.cos(up), h + r * np.cos(up[::-1])]
    radii, z = np.r_[radii[:6], r, r, radii[6:]], np.r_[z[:6], -h, h, z[6:]]
    points, faces = _rings(np.broadcast_to(radii[:, None], (14, 24)), z, 24)
    points = np.concatenate([points, [[0, 0, -h - r], [0, 0, h + r]]]).astype(np.float32)
    return points, faces


def _skin(n: int, c: float, r: float, strands: int, lay: float) -> tuple:
    """The rope at rest, straight along z about the origin: its points with the rods that pull them, its faces, and both as arrays."""
    from palladion.figures import record

    long, pitch = n * c, 2 * r * lay
    sides, step = (8 * strands, min(pitch / 12, c / 3)) if strands else (18, c / 4)
    rings = int(np.clip(math.ceil(long / step), 2 * n, 90000 // sides)) + 1
    z, radii = np.linspace(-long / 2, long / 2, rings), np.full(sides, r)
    if strands:  # as many round ones as lie about the middle, each touching the next, wound up: the skin's lines go with them
        s = math.sin(math.pi / strands)
        small = r * s / (1 + s)
        t = (2 * math.pi * np.arange(sides) / sides + math.pi / strands) % (2 * math.pi / strands) - math.pi / strands
        radii = (r - small) * np.cos(t) + np.sqrt(np.maximum(small**2 - ((r - small) * np.sin(t)) ** 2, 0))
    size = np.ones(rings + 4)
    size[:2], size[-2:] = (.55, .85), (.85, .55)
    z = np.r_[z[0] - np.array([.25, .12]) * r, z, z[-1] + np.array([.12, .25]) * r]
    points, faces = _rings(size[:, None] * radii, z, sides, 2 * math.pi * z[:, None] / pitch if strands else 0.)
    points = np.concatenate([points, [[0, 0, z[0] - .05 * r], [0, 0, z[-1] + .05 * r]]])

    # Each point goes with the two rods whose middles it lies between, more with the nearer.
    at = np.clip((points[:, 2] + long / 2) / c - .5, 0, n - 1)
    first = np.minimum(np.floor(at), n - 2).astype(int)
    w = at - first
    w = w * w * (3 - 2 * w)
    pulls = np.zeros((len(points), 2), [("of", "<u4"), ("share", "<f4")])
    pulls["of"], pulls["share"] = np.stack([first, first + 1], 1), np.stack([1 - w, w], 1)
    boxes = np.concatenate([np.full((n, 3), np.inf), np.full((n, 3), -np.inf)], 1)
    for k in range(2):
        np.minimum.at(boxes[:, :3], first + k, points)
        np.maximum.at(boxes[:, 3:], first + k, points)
    bends = np.zeros(0, [("first", "<u4"), ("pieces", "<u4"), ("along", "<f4", 4)])
    fields = dict(Begins=(2 * np.arange(len(points) + 1)).astype(np.uint32), Pulls=pulls.reshape(-1), Bends=bends, Turns=True)
    skin = record.skin_bytes(record.Skin(points, boxes, float(r), [("Joints", fields)], 0, None))
    number = np.arange(len(points), dtype=np.uint32)
    mesh = record.mesh_bytes(dict(Points=len(points), Indices=faces.astype(np.uint32).reshape(-1), Vertices=number, Shares=number, Uvs=np.zeros(0, np.float32)))
    return skin, mesh, (points.reshape(-1), faces.astype(np.uint32).reshape(-1), np.zeros(0))


def _program(n: int, c: float) -> bytes:
    """From where each rod is, seven numbers, its place and its turn (w first), to the matrix that takes it there from where it lies in the straight rope."""
    from palladion.figures import record

    back = np.tile([1., 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0], (n, 1))
    back[:, 11] = (n / 2 - .5 - np.arange(n)) * c
    inputs = np.tile([0., 0, 0, 1, 0, 0, 0], (n, 1))
    known, told = back.size, inputs.size
    steps = np.zeros((n, 3), [("op", "<u2"), ("how", "<u2"), ("count", "<u4")])
    steps["op"], steps["count"] = (269, 256, 257), (9, 12, 12)  # eval/rig.h: FromQuat, Pack, Mul12
    i = np.arange(n)[:, None]
    of = known + 7 * i
    gives = known + told + 33 * i
    args = np.concatenate([of + 3, gives + np.arange(9), of + np.arange(3), gives + 9, 12 * i], 1).astype(np.uint32)
    return record.program_bytes(dict(numbers=np.concatenate([back.reshape(-1), inputs.reshape(-1)]), inputs=[f"{k}.{x}" for k in range(n) for x in ("x", "y", "z", "w", "i", "j", "k")],
                                     steps=steps.reshape(-1), args=args.reshape(-1), curves=[], outputs=np.zeros(0, np.uint32),
                                     parts=[((gives + 21).reshape(-1).astype(np.uint32), np.zeros(0, np.uint32))]))


__all__ = ["Rope"]
