"""Cloth, and the wind that moves it: `P.Cloth`, `P.Wind`, `P.Fabric`.

A cloth is a surface whose points the engine works out, moment after moment, from what its fabric is, what holds it and what
blows on it. An author says those; the folds come by themselves. Metres, kilograms, newtons and seconds."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.core import Node, Surface, bakes, invocation, shapes
from palladion.core.bakes import Fabric as FabricNumbers
from palladion.core.nodes import SURFACE_MAPS
from palladion.mobject import at_line
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, is_expr

from . import cut
from .coloring import SurfaceHandle, surface_look
from .solids import _refuse

# By measure, along warp and weft: kg/m2; N/m; N/m; N m. Middling pieces of each kind, as textile laboratories publish them.
FABRICS = {
    "silk": (.055, (1200, 1200), 30, (3e-6, 3e-6)), "chiffon": (.035, (800, 800), 15, (1.2e-6, 1.2e-6)),
    "nylon": (.065, (2500, 2500), 120, (5e-6, 5e-6)), "cotton": (.12, (1500, 1200), 60, (8e-6, 6e-6)),
    "linen": (.17, (2000, 1800), 90, (2.2e-5, 1.8e-5)), "wool": (.25, (1200, 1000), 60, (1.6e-5, 1.2e-5)),
    "denim": (.4, (3000, 2500), 250, (9e-5, 6e-5)), "canvas": (.42, (4000, 3500), 400, (2.5e-4, 2e-4)),
    "leather": (.7, (5000, 5000), 1500, (6e-4, 6e-4)), "rubber": (.9, (2000, 2000), 700, (2.2e-4, 2.2e-4)),
    "paper": (.08, (20000, 20000), 7000, (4e-4, 3e-4)),
}
# How wide the seam round a piece of it is where nobody says, metres: folded over twice and sewn, so three layers lie there, and they bend
# as eight do. The rest is cut and left so.
HEMS = {"silk": .008, "chiffon": .005, "nylon": .025, "cotton": .02, "linen": .025, "wool": .03, "denim": .02, "canvas": .04}
_HEM = (3., 8.)
_PATCH = (4., 14.)  # the same where a corner or a place is held: every sail, sheet and flag is sewn up there
_MOST, _LEAST = 50_000, 3_000  # points of a cloth whose spacing nobody says
_DRAFT = 4_500  # of a draft: its large shapes then go as the final's do, at a fraction of the time (the cloth study)


class Fabric:
    """What a cloth is made of. `P.Fabric("silk")` prints its numbers, and `P.Fabric("silk", weight=.12)` changes one.
    `weight` is kg a square metre; `stretch`, along warp and weft, and `shear` are what it takes to draw a metre's width of it
    out, N/m; `bend` is how stiff it is to fold, N m, by which its folds are wide or narrow; `friction` is on itself and on others."""

    def __init__(self, name: str = "cotton", *, weight=None, stretch=None, shear=None, bend=None, friction=None):
        if name not in FABRICS:
            _refuse(f"P.Fabric({name!r}): there are {', '.join(FABRICS)}")
        w, s, h, b = FABRICS[name]

        def both(v):
            v = tuple(v) if isinstance(v, (tuple, list)) else (v, v)
            return tuple(map(float, v))

        self.name = name
        self.numbers = FabricNumbers(float(w if weight is None else weight), both(s if stretch is None else stretch), float(h if shear is None else shear),
                                     both(b if bend is None else bend), .35 if friction is None else float(friction))
        n = self.numbers
        if not all(math.isfinite(v) and v > 0 for v in (n.weight, *n.stretch, n.shear)) or not all(math.isfinite(v) and v >= 0 for v in (*n.bend, n.friction)):
            _refuse(f"{self!r}: weight, stretch and shear are above 0, bend and friction not below")

    def __repr__(self) -> str:
        n = self.numbers
        return (f"P.Fabric({self.name!r}, weight={n.weight:g}, stretch=({n.stretch[0]:g}, {n.stretch[1]:g}), shear={n.shear:g}, "
                f"bend=({n.bend[0]:g}, {n.bend[1]:g}), friction={n.friction:g})")

    @property
    def fold(self) -> float:
        """About how wide its smallest folds are, metres: where its weight and its stiffness are even."""
        return (max(self.numbers.bend) / (self.numbers.weight * 9.81)) ** (1 / 3)


class Wind(Mobject):
    """Wind over the whole scene: `P.Wind((7, 0, 0), gusts=.5)` blows towards +x at 7 metres a second, and half as much again comes and
    goes in lumps that go along with it, the largest `lumps` metres wide. What gives way to it does when it is added to the
    scene: cloth. `only=flag` or `exclude=[sail]` narrows that.

    It freshens and turns as anything is animated: `scene.play(wind.animate.set(velocity=(12, 3, 0)), run_time=2)`."""

    def __init__(self, velocity=(5, 0, 0), *, gusts=.3, lumps: float = 1.5, only=None, exclude=None, key: str | None = None):
        bakes.made = True
        if is_expr(lumps) or not (math.isfinite(lumps) and lumps > 0):
            _refuse(f"P.Wind(lumps={lumps!r}): metres, a number above 0")
        super().__init__(bakes.Wind(lumps=lumps, only=_nodes(only), exclude=_nodes(exclude), key=key, type_name="Wind"))
        # A public name: `.animate` gives a chain its own views of what stands in one.
        self.along = tuple(ValueTracker(v) for v in _three(velocity, "velocity"))
        self.node.velocity = tuple(t.value for t in self.along)
        self.gusts = gusts

    def _taken_with(self) -> list:
        return [*super()._taken_with(), *self.along]

    @property
    def velocity(self):
        """Metres a second, x, y, z."""
        return tuple(t.get_value() for t in self.along)

    @velocity.setter
    def velocity(self, value) -> None:
        for t, v in zip(self.along, _three(value, "velocity"), strict=True):
            t.set_value(v)

    @property
    def gusts(self):
        """How much of its speed comes and goes: 0 for an even wind, 1 for a storm's."""
        return self._get_number("gusts")

    @gusts.setter
    def gusts(self, value) -> None:
        self._set_number("gusts", value)


class Pin(Mobject):
    """What holds some points of a cloth: `Cloth.pin` gives it. `cloth.release(pin)` lets go."""

    def __init__(self, cloth: Cloth, points: np.ndarray, to: Node | None, slack):
        super().__init__(bakes.Pin(points, to, type_name="Pin"))
        self.cloth = cloth
        self.slack = slack

    def _held_with(self) -> list:
        return [self.cloth]  # the film has it as soon as it has the cloth

    @property
    def strength(self):
        return self._get_number("strength")

    @strength.setter
    def strength(self, value) -> None:
        self._set_number("strength", value)

    @property
    def slack(self):
        """Metres of rope between what holds it and the cloth: 0 holds it where it is. `scene.play(pin.animate.set(slack=.5))` pays the
        rope out, and back to 0 hauls it in."""
        return self._get_number("slack")

    @slack.setter
    def slack(self, value) -> None:
        if not is_expr(value) and not (math.isfinite(value) and value >= 0):
            _refuse(f"slack={value!r}: metres, a number not below 0")
        self._set_number("slack", value)


class Cloth(SurfaceHandle):
    """Cloth, which hangs, flies and falls by itself: `P.Cloth(width=3, height=2, fabric="nylon", pinned=(P.LEFT, pole))`.

    `width` and `height` stand up with their front to the viewer, `width` and `depth` lie; or give a closed flat shape as its
    cut, with holes if it has some: `P.Annulus(.15, .9)` is a skirt. A mesh, a solid or a surface makes cloth of that shape, unstrained as it stands
    there: a tent, a sack, a jacket out of a file. It takes the place of it, so add the cloth and not the mesh. `fabric` is a name (silk, chiffon, nylon, cotton, linen, wool, denim, canvas, leather, rubber, paper) or a `P.Fabric`.

    `pinned` says what holds it: an edge or a corner, `P.LEFT`, `P.LEFT + P.OUT`, or a place on it, counted where the cloth lies then; with
    what it is held to and goes along with, `(P.LEFT, pole)`; or a list of these. A corner and a place are a small patch, sewn up as a sail's is. `cloth.pin(place, to=yard)` does the same later in the script,
    and `cloth.release(...)` lets go, at that line of the story.

    `touches` is what it lies on, meets and can't go through, one or a list: solids, meshes, surfaces and groups of them, as the scene moves
    and bends them, seen or hidden. It meets itself in any case. Nothing else stops it: a floor that isn't named lets it fall.

    In a group it is worked out in that group: `ship.add(flag)`, and it feels the ship's way as wind and its starts, stops and turns.
    `inertia=0` leaves that out, so that the ship may be moved without working it out anew; a number between is as much of it, and 1, all of it, is what there is.

    `settle` is how many seconds it has been moving when the scene begins; left out, two where it is pinned in a wind, which it
    then flies in already, and none else. `hem` is how wide the seam all round it is, metres, three layers sewn together, which keeps
    an edge from fraying into small folds; left out, as such a fabric is sewn, and 0 is an edge cut with scissors. `spacing` is how far apart its points lie, metres; left out, it comes from
    how fine the fabric folds. The colours and materials are `Mesh`'s."""

    def __init__(self, cut_out=None, *, width=None, height=None, depth=None, fabric="cotton", pinned=None, touches=None,
                 inertia: float = 1, settle: float | None = None, hem: float | None = None, spacing: float | None = None, color=None, opacity=None,
                 roughness=.8, metalness=0.0, normal=None, occlusion=None, material=None, key: str | None = None):
        from palladion.theme.colors import WHITE

        bakes.made = True
        what = type(self).__name__
        touched = _nodes(touches) or ()
        if not all(isinstance(t, Node) for t in touched):
            _refuse(f"P.{what}(touches={touches!r}): solids and meshes of the scene, one or a list")
        numbers_said(what, inertia=inertia, hem=hem, spacing=spacing)
        self.fabric = fabric if isinstance(fabric, Fabric) else Fabric(fabric)
        made = None
        if isinstance(node := getattr(cut_out, "node", None), Surface):
            if width is not None or height is not None or depth is not None:
                _refuse(f"P.{what}: a mesh has its own size; leave width=, height= and depth= out")
            made = _sewn(what, cut_out, spacing, self.fabric)
            start, faces, pattern, draft, area = made.start, made.faces, made.flat, made.draft, made.area
            side, seam, over = math.sqrt(area), start, bakes.Over(made.on, made.over, shapes.constant(start, faces, normals="smooth", crease=None, uvs=None, colors=None))
            drawn, held = made.drawn, shapes.constant(made.drawn, made.drawn_faces, normals="smooth", crease=None, uvs=made.uvs, colors=None)
        else:
            start, faces, pattern, draft = _cut(what, cut_out, width, height, depth, spacing, self.fabric)
            low = pattern.min(0)
            size = np.maximum(pattern.max(0) - low, 1e-9)
            area, side, seam, over = _area(pattern, faces), size.min(), pattern, None
            drawn, held = start, shapes.constant(start, faces, normals="smooth", crease=None, uvs=(pattern - low) / size, colors=None)
        still = dict(place=drawn, velocity=np.zeros_like(drawn), names=[], values=[])
        shape = shapes.Shape(held, shapes.write_blocks([still], held, 1., exact=False), 1, True, ())
        node = Surface(mesh=(drawn[held.numbers][held.vertices].reshape(-1), held.indices.reshape(-1).astype(np.uint32), np.zeros(0)),
                       uvs=held.uvs.reshape(-1).astype(float), double_sided=True, key=key, type_name=what)
        node.shape, node.sample_time = shape, X.time()
        node.cloth = bakes.Cloth(pattern, start, self.fabric.numbers, float(inertia), None if settle is None else float(settle),
                                 layers=_hemmed(seam, faces, min(HEMS.get(self.fabric.name, 0), side / 16) if hem is None else float(hem)), touches=tuple(touched), draft=draft, faces=faces, area=area,
                                 apart=made is not None, over=over)
        surface_look(node, what, material=material, color=color, default=WHITE, color_by=None, palette=None, color_range=None, metalness=metalness,
                     roughness=roughness, normal=normal, occlusion=occlusion)
        if made is not None and color is None and material is None:
            _pictured(node, cut_out.node)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node)
        self._spaced = float(np.sqrt(2 / 3**.5 * node.cloth.area / len(faces) * 2))
        self.pins: list[Pin] = []
        for place, to in _pins(pinned):
            self.pin(place, to=to)

    def pin(self, place, *, to=None, slack=0) -> Pin:
        """Holds an edge, a corner or a place of it, `to` an object that it then goes along with, on a rope of `slack` metres. What it gives
        back is what `release` takes."""
        node = to.node if isinstance(to, Mobject) else to
        if to is not None and node is None:  # a group is its members, and stands nowhere itself
            _refuse(f"Cloth.pin(to={to!r}): a group has no place of its own that a cloth could go along with. Name the one of its members that holds it, "
                    "as (P.LEFT, ship[0]), which goes where the group goes")
        if node is not None and not isinstance(node, Node):
            _refuse(f"Cloth.pin(to={to!r}): an object of the scene")
        if (state := at_line.script()) is not None and state.holds(self) is not None:
            raise NotImplementedError("Cloth.pin after a play: what takes hold of a cloth in the middle of the story is not worked out yet. Pin it before the "
                                      "first play, and release it when it should be free")
        points, patch = self._held_at(place)
        pin = Pin(self, points, node, slack)
        if patch:
            self._sew_up(points, patch)
        self.node.cloth.pins.append(pin.node)
        self.pins.append(pin)
        return pin

    pin.plain_read = True

    def release(self, *which) -> Cloth:
        """Lets go, from this line of the story on: of pins, or of all that hold a place, or of everything."""
        pins = []
        for w in which:
            if isinstance(w, Pin):
                pins.append(w)
                continue
            at, _ = self._held_at(w)
            mine = [p for p in self.pins if np.isin(p.node.points, at).any()]
            if not mine:
                _refuse(f"Cloth.release({w!r}): nothing holds it there")
            pins.extend(mine)
        for p in pins if which else self.pins:
            if not at_line.plays(p, lambda p=p: p.animate(run_time=0).set(strength=0)):
                p.strength = 0
        return self

    release.plain_read = True

    def _copied(self) -> None:
        super()._copied()
        self.node.cloth = replace(self.node.cloth, pins=[p.node for p in self.pins])

    def _held_at(self, place) -> tuple[np.ndarray, float]:
        """The points of an edge, a corner (a direction, P.LEFT + P.OUT) or a place, and of the last two how far the patch reaches."""
        start = self.node.cloth.start
        at = np.asarray([fold(v) for v in place], dtype=object)
        if at.shape == (2,):
            at = np.append(at, 0.)
        if at.shape != (3,) or any(map(is_expr, at)) or not np.isfinite(at.astype(float)).all():
            _refuse(f"Cloth.pin({place!r}): an edge or a corner, P.LEFT or P.LEFT + P.OUT, or a place, three numbers")
        at = at.astype(float)
        low, high = start.min(0), start.max(0)
        patch = max(1.05 * self._spaced, .02 * math.sqrt(self.node.cloth.area))
        flat = high - low < 1e-6
        named = np.isin(at, (-1., 0., 1.)).all() and at.any()
        if named and not flat[at != 0].any():
            axes = np.flatnonzero(at)
            side = np.where(at > 0, high, low)
            hold = (np.abs(start - side)[:, axes] < .3 * self._spaced).all(1)
            if len(axes) == 1:
                return np.flatnonzero(hold), 0.
            off = np.sqrt((((start - side) / np.where(flat, 1, high - low))[:, axes] ** 2).sum(1))  # a cut may have no point just there
            middle = start[int(np.argmin(np.where(hold, -1, off)))]
            return np.flatnonzero(((start - middle) ** 2).sum(1) <= patch**2), patch
        off = np.sqrt(((self._standing() - at) ** 2).sum(1))
        if off.min() > 2 * self._spaced:
            if named:
                _refuse(f"Cloth.pin({place!r}): it has no such edge, for it is flat that way, and as a place that is {off.min():.3g} m away from it. "
                        "A cloth that stands goes from P.IN to P.OUT, one that lies from P.DOWN to P.UP")
            _refuse(f"Cloth.pin({place!r}): the cloth is {off.min():.3g} m away from there")
        return np.flatnonzero(off <= max(patch, off.min() * 1.001)), patch

    def _sew_up(self, points: np.ndarray, patch: float) -> None:
        """More layers where a corner or a place is held, that run out into the cloth."""
        from scipy.spatial import cKDTree

        cloth = self.node.cloth
        far = cKDTree(cloth.start[points]).query(cloth.start[cloth.faces].mean(1))[0]
        share = np.clip(2 - far / (1.5 * patch), 0, 1)[:, None]
        sewn = 1 + share * (np.array(_PATCH) - 1)
        cloth.layers = sewn if cloth.layers is None else np.maximum(cloth.layers, sewn)

    def _standing(self) -> np.ndarray:
        """Its points at the start, where they stand in the scene now."""
        try:
            return _standing(self, self.node.cloth.start)
        except TypeError:
            _refuse("Cloth.pin: a place on it is asked for while the cloth itself follows something that moves; name an edge or a corner, P.LEFT")


def _standing(thing: Mobject, points: np.ndarray) -> np.ndarray:
    """Points of something where they are in the scene now; a TypeError where that changes as it plays."""
    from palladion.mobject.frame import map_points
    from palladion.mobject.membership import to_scene

    (at, off), = to_scene(thing, map_points(thing.node, points, None))
    return np.asarray(at, float).reshape(-1, 3) + [0. if v is None else float(v) for v in off]


def _pins(pinned) -> list[tuple]:
    """Each place that `pinned=` names, and what it is held to."""
    if pinned is None:
        return []
    if isinstance(pinned, dict):
        return list(pinned.items())
    held = lambda p: isinstance(p, tuple) and len(p) == 2 and isinstance(p[1], (Mobject, Node))  # noqa: E731
    if isinstance(pinned, list):
        return [p if held(p) else (p, None) for p in pinned]
    return [pinned if held(pinned) else (pinned, None)]


def _nodes(things):
    """The nodes of one or several things of the scene; a group has none of its own, and is its members."""
    if things is None:
        return None
    out = []
    for t in things if isinstance(things, (list, tuple)) else [things]:
        if isinstance(t, Mobject) and t.node is None:
            out.extend(_nodes(t.submobjects))
        else:
            out.append(t.node if isinstance(t, Mobject) else t)
    return out


def _three(v, name: str) -> tuple:
    v = tuple(fold(x) for x in v)
    if len(v) == 2:
        v = (*v, 0.)
    if len(v) != 3 or any(not is_expr(x) and not math.isfinite(x) for x in v):
        _refuse(f"{name}={v!r}: three numbers, x, y, z")
    return v


def _hemmed(pattern: np.ndarray, faces: np.ndarray, hem: float, sewn: np.ndarray | None = None) -> np.ndarray | None:
    """For each triangle how many layers lie there and how many times as stiff they bend. One that the hem covers in part has that part
    of it, so that a coarse cloth has a hem of the same weight. `pattern`: its points, flat or in space; `sewn`: rims that have none."""
    if hem <= 0:
        return None
    from scipy.spatial import cKDTree

    rims = cut.rim_edges(faces)
    if sewn is not None and len(sewn):
        name = lambda e: np.sort(np.asarray(e, np.int64), 1) @ (len(pattern), 1)  # noqa: E731
        rims = rims[~np.isin(name(rims), name(sewn))]
    if not len(rims):  # shut all round, as a ball
        return None
    a, b = (pattern[k] for k in rims.T)
    n = max(1, math.ceil(float(np.sqrt(((b - a) ** 2).sum(1)).max()) / (hem / 4)))
    rim = cKDTree((a[:, None] + (b - a)[:, None] * (np.arange(n) / n)[:, None]).reshape(-1, pattern.shape[1]))
    corners = pattern[faces]
    near = np.flatnonzero(rim.query(corners.reshape(-1, pattern.shape[1]))[0].reshape(-1, 3).min(1) < hem)
    i, j = np.divmod(np.arange(64), 8)
    u, v = (i + .5) / 8, (j + .5) / 8
    u, v = np.where(u + v > 1, 1 - u, u), np.where(u + v > 1, 1 - v, v)  # 64 places, even over a triangle
    at = np.einsum("kc,fcx->fkx", np.stack([1 - u - v, u, v], 1), corners[near])
    part = np.zeros(len(faces))
    part[near] = (rim.query(at.reshape(-1, pattern.shape[1]))[0].reshape(len(near), -1) < hem).mean(1)
    return 1 + part[:, None] * (np.array(_HEM) - 1)


def _outlines(what: str, shape) -> list[np.ndarray]:
    """The closed lines of a flat shape, each a row of places near enough to each other that a curve is one."""
    if hasattr(shape, "get_subpaths") and not hasattr(shape, "get_vertices"):
        t = (np.arange(24) / 24)[:, None]
        rims = []
        for path in shape.get_subpaths():
            curves = np.asarray(path, float).reshape(-1, 4, 3)
            a, b, c, d = (curves[:, None, k] for k in range(4))
            along = a * (1 - t) ** 3 + 3 * b * t * (1 - t) ** 2 + 3 * c * t**2 * (1 - t) + d * t**3
            straight = (np.linalg.norm(b - a, axis=-1) + np.linalg.norm(c - b, axis=-1) + np.linalg.norm(d - c, axis=-1) < np.linalg.norm(d - a, axis=-1) * (1 + 1e-9))[:, 0]
            rims.append(np.concatenate([p[:1] if s else p for p, s in zip(along, straight, strict=True)]))
    else:
        try:
            points = np.asarray(shape.get_vertices() if hasattr(shape, "get_vertices") else shape, float)
        except (TypeError, ValueError):
            points = np.zeros(0)
        if points.ndim != 2 or points.shape[1] not in (2, 3):
            _refuse(f"P.{what}(shape): a closed flat shape, as P.Polygon, P.Circle or P.Annulus, or its corners, three at least")
        rims = [np.pad(points, ((0, 0), (0, 3 - points.shape[1])))]
    if not rims or min(map(len, rims)) < 3:
        _refuse(f"P.{what}(shape): a closed flat shape, as P.Polygon, P.Circle or P.Annulus, or its corners, three at least")
    return rims


def _spaced(rim: np.ndarray, spacing: float) -> np.ndarray:
    """A line whose places lie closer than the cloth's points will, as a curve's do, with as many as those; its corners stay."""
    ahead = np.roll(rim, -1, 0) - rim
    long = np.linalg.norm(ahead, axis=1)
    if long.min() >= .7 * spacing:
        return rim
    way = ahead / np.maximum(long, 1e-300)[:, None]
    corner = np.flatnonzero((way * np.roll(way, 1, 0)).sum(1) < .9)  # turns by more than 25 degrees
    if not len(corner):
        corner = np.zeros(1, int)
    out = []
    for a, b in zip(corner, [*corner[1:], corner[0] + len(rim)], strict=True):
        piece = rim[np.arange(a, b + 1) % len(rim)]
        gone = np.append(0, np.cumsum(np.linalg.norm(np.diff(piece, axis=0), axis=1)))
        n = max(1 if len(corner) > 2 else 3, round(gone[-1] / spacing))
        s = np.arange(n) / n * gone[-1]
        out.append(np.stack([np.interp(s, gone, piece[:, k]) for k in range(2)], 1))
    return np.concatenate(out)


def _area(pattern: np.ndarray, faces: np.ndarray) -> float:
    a = pattern[faces[:, 1]] - pattern[faces[:, 0]]
    b = pattern[faces[:, 2]] - pattern[faces[:, 0]]
    return float(np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]).sum() / 2)


def spaced_for(area: float, fabric: Fabric, spacing: float | None = None) -> tuple[float, bool]:
    """How far apart the points of so much of a fabric lie, unless that is said, and whether that is a draft."""
    each = 2 / 3**.5 * area
    if spacing is None:
        spacing = min(max(.6 * fabric.fold, math.sqrt(each / _MOST)), math.sqrt(each / _LEAST))
    if draft := invocation.draft() and each / spacing**2 > 1.2 * _DRAFT:
        spacing = math.sqrt(each / _DRAFT)
    return spacing, bool(draft)


@dataclass
class _Sewn:
    """A mesh as cloth: what is worked out, of even triangles each laid flat by itself, and what is drawn over it, the mesh with its picture's coordinates."""

    start: np.ndarray
    faces: np.ndarray
    flat: np.ndarray  # a corner
    draft: bool
    area: float
    drawn: np.ndarray
    drawn_faces: np.ndarray
    uvs: np.ndarray | None  # a corner
    on: np.ndarray
    over: np.ndarray


def _pictured(node, own) -> None:
    """Gives a cloth the picture that the mesh wears that it is made of, and the holes that this cuts."""
    maps = [m for m in own.maps if m.kind in ("color", "cut") and m.uv_set == 0]
    if not any(m.kind == "color" for m in maps):
        return
    paints = {id(m.paint.node): m.paint.node for m in maps}
    for k, paint in paints.items():
        node.add(at := paint.copy())
        paints[k] = at
    node.maps = tuple(sorted([*(replace(m, paint=replace(m.paint, node=paints[id(m.paint.node)])) for m in maps), *node.maps], key=lambda m: SURFACE_MAPS[m.kind]))
    node.base_color, node.cut = own.base("base_color"), own.cut


def _sewn(what: str, thing, spacing, fabric: Fabric) -> _Sewn:
    """A mesh or a formula's surface, where it stands in the scene, is the shape that the cloth has unstrained."""
    from .even import even, finer, laid_flat, stands_over, welded

    node = thing.node
    if node.mesh is not None:
        faces, uvs = node.mesh[1].reshape(-1, 3).astype(np.int64), None if node.uvs is None else np.asarray(node.uvs, float).reshape(-1, 2)
        points = np.asarray(node.mesh[0], float).reshape(-1, 3)
    else:
        nu, nv = node.samples
        points, k = thing._points(), (np.arange(nu - 1)[:, None] * nv + np.arange(nv - 1)).reshape(-1)
        if len(points) != nu * nv:
            _refuse(f"P.{what}(surface): the formula has no place for some of its points")
        faces = np.concatenate([np.stack([k, k + nv, k + nv + 1], 1), np.stack([k, k + nv + 1, k + 1], 1)])
        uvs = np.stack(np.meshgrid(np.linspace(0, 1, nu), np.linspace(0, 1, nv), indexing="ij"), -1).reshape(-1, 2)
    try:
        points = _standing(thing, points)
    except TypeError:
        _refuse(f"P.{what}(mesh): it follows something that moves, so it has no one place where the cloth begins; give one that stands")
    uvs = np.zeros((len(faces), 3, 2)) if uvs is None else uvs[faces]
    P, F, left = welded(points, faces)
    area = float(np.linalg.norm(np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]), axis=1).sum() / 2)
    if not area > 0:
        _refuse(f"P.{what}(mesh): its triangles have no area")
    spacing, draft = spacing_for(what, area, fabric, spacing)
    e = even(P, F, spacing)
    D, T, uvs = finer(P, F, uvs[left], 1.5 * spacing)
    way = np.zeros_like(D)
    for k in range(3):
        np.add.at(way, T[:, k], np.cross(D[T[:, 1]] - D[T[:, 0]], D[T[:, 2]] - D[T[:, 0]]))
    flat = laid_flat(e.points, e.faces, np.tile((1e-3, 0., -1.), (len(e.faces), 1)))  # the warp hangs down, and lies along x where it can't
    return _Sewn(e.points, e.faces, flat, draft, area, D, T, uvs, *stands_over(e.points, e.faces, D, way, .5 * spacing)[:2])


def numbers_said(what: str, *, inertia=1, hem=None, spacing=None) -> None:
    """Refuses numbers of a cloth, or of a figure's garment, that are none."""
    number = lambda v: isinstance(v, (int, float, np.number)) and math.isfinite(v)  # noqa: E731
    if not (number(inertia) and 0 <= inertia <= 1):
        _refuse(f"P.{what}(inertia={inertia!r}): a number from 0 to 1")
    if hem is not None and not (number(hem) and hem >= 0):
        _refuse(f"P.{what}(hem={hem!r}): metres, a number not below 0")
    if spacing is not None and not (number(spacing) and spacing > 0):
        _refuse(f"P.{what}(spacing={spacing!r}): metres, a number above 0")


def spacing_for(what: str, area: float, fabric: Fabric, spacing) -> tuple[float, bool]:
    if spacing is not None and 2 / 3**.5 * area / spacing**2 > 2_000_000:
        _refuse(f"P.{what}(spacing={spacing:g}): that is more than two million points")
    return spaced_for(area, fabric, spacing)


def _cut(what: str, shape, width, height, depth, spacing, fabric: Fabric) -> tuple[np.ndarray, np.ndarray, np.ndarray, bool]:
    """Its points in space, its triangles, its points in the plane of the cloth, warp along x, and whether it is a draft."""
    if shape is None:
        said = {k: v for k, v in (("width", width), ("height", height), ("depth", depth)) if v is not None}
        if len(said) != 2 or any(is_expr(v) or not math.isfinite(v) or v <= 0 for v in said.values()):
            _refuse(f"P.{what}({', '.join(f'{k}={v!r}' for k, v in said.items())}): two of its sides, numbers above 0: width= and height= stand it up, "
                    "width= and depth= lay it down")
        axes = [dict(width=0, depth=1, height=2)[k] for k in said]
        a, b = map(float, said.values())
        rims = [np.array([(-a / 2, -b / 2), (a / 2, -b / 2), (a / 2, b / 2), (-a / 2, b / 2)])]
    else:
        if width is not None or height is not None or depth is not None:
            _refuse(f"P.{what}: a cut has its own size; leave width=, height= and depth= out")
        rims = _outlines(what, shape)
        points = np.concatenate(rims)
        flat = np.flatnonzero(np.ptp(points, axis=0) < 1e-6)
        if len(flat) != 1:
            _refuse(f"P.{what}(shape): it has to lie in one of the scene's planes, and is turned by turning the cloth")
        axes, middle = [k for k in range(3) if k != flat[0]], points[0]
        rims = [r[:, axes] for r in rims]
    areas = [abs(float(np.sum(r[:, 0] * np.roll(r[:, 1], -1) - np.roll(r[:, 0], -1) * r[:, 1]))) / 2 for r in rims]
    area = 2 * max(areas) - sum(areas)  # one outline, and holes in it
    if not area > 0:
        _refuse(f"P.{what}(shape): one closed outline, and holes in it if there are some, that encloses some cloth")
    spacing, draft = spacing_for(what, area, fabric, spacing)
    if shape is not None:
        rims = [_spaced(r, spacing) for r in rims]
    pattern, faces = cut.cut(rims, spacing)
    start = np.zeros((len(pattern), 3))
    start[:, axes] = pattern
    if shape is not None:
        start[:, 3 - sum(axes)] = middle[3 - sum(axes)]
    return start, faces, pattern, draft

