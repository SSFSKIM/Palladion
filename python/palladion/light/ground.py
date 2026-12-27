"""The space that a drawing shows, for the light on it (C2, docs/doperpowers/specs/2026-12-26-c2-ground.md): a lit shape as a floor or a wall
of a `P.Ground`, and the sheets in which what throws a shadow or gives a lamp's light a shape stands there.

A ground is said in the places of the drawing. `Floor` keeps how a lit shape lay in it as it was lit, and what stands there is worked out as it is seen
from that shape, and written in the shape's own coordinates. So a room keeps its shadows wherever it goes, with all that stands in it, and a copy of it has its own.

What lies on a card in the world (`P.InWorld`) lies here by its place on that, however the card stands, as the engine takes it (`on_its_card`): where "the scene" is
said below, it is the sheet, the card's or the scene's own."""

from __future__ import annotations

import functools
import math
from dataclasses import dataclass, field, replace
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.core import Form as FormNode
from palladion.core import FormCaster, FormPiece, SoftPicture
from palladion.core.nodes import _Path2D
from palladion.core.scene import SceneInvalid
from palladion.ground import Eye, Plane, Space, Surface, unit
from palladion.ground import place as place_of
from palladion.ir import schema_fb as fb
from palladion.mobject.embed import _card_above, on_its_card
from palladion.mobject.frame import add, mul
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint
from palladion.rig.points import Place

from . import Flat  # which is there by then

#: How wide the edge of a shadow is where the thing stands, of how large the thing is (`lamp.SPREADS` is what it gains).
CRISP = .0015
#: The most that a thing whose feet are drawn at two depths is turned by them.
TURNS = math.radians(45)
#: Up to how many times how large the thing is its shadow goes on getting softer, and the most pictures there are of it for that.
SOFTENS, LEVELS = 3.0, 7
#: What is drawn so many times smaller than before us is as good as at the horizon: a lamp's window needn't stand before it.
FAR = 100.0

#: The picture's own.
PICTURE = Plane(np.array([0.0, 0.0, 1.0]), 0.0)
#: A map that leaves everything where it is.
STILL = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


class OnSurface(Flat):
    """The form of what is drawn on a `surface` of a ground, which is that plane as its painter's eye sees it."""

    _lies = True

    def __init__(self, surface: Surface):
        super().__init__()
        self.space = surface.ground.space()  # which one in the world refuses
        self.surface, self.plane = surface, surface.plane

    def _on(self, node, place, body, k: int) -> FormNode:
        """As what the shape is lit by, whose own coordinates `place` takes to the drawing's."""
        inner, eye = _paint._inverse(place), self.space.eye
        row = _row(inner, self.plane.row)
        return FormNode([FormPiece("plane", (0, 1))], [tuple(map(float, row / np.linalg.norm(row[:3]))), (*applied(inner, eye.x, eye.y), eye.k / _size(inner), 0.0)])


def alike(a: Space, b: Space) -> bool:
    """Whether two grounds are of one space, however high each lies: one eye sees both, and they are up the same way."""
    return np.allclose((a.eye.x, a.eye.y, a.eye.k, *a.up), (b.eye.x, b.eye.y, b.eye.k, *b.up), atol=1e-9)


# -- maps, six numbers or values each, as a paint's place has them ----------------------------------------------------------
def applied(m, x, y) -> tuple:
    """Where a map takes (x, y), numbers, values or arrays."""
    a, b, c, d, e, f = m
    if any(map(is_expr, (*m, x, y))):
        return add(add(mul(a, x), mul(c, y)), e), add(add(mul(b, x), mul(d, y)), f)
    return a * x + c * y + e, b * x + d * y + f


def _undo(m, x, y) -> tuple:
    """The place that `m` takes to (x, y)."""
    if not any(map(is_expr, m)):
        return applied(_paint._inverse(m), x, y)
    a, b, c, d, e, f = m
    area, x, y = a * d - b * c, x - e, y - f
    area = X.where(area == 0, 1.0, area)  # a room that grows out of nothing
    return (d * x - c * y) / area, (a * y - b * x) / area


def _size(m):
    """How much larger a map makes things, and how high they lie over the picture."""
    area = m[0] * m[3] - m[1] * m[2]
    return X.sqrt(abs(area)) if is_expr(area) else abs(area) ** .5


def _now(node) -> tuple:
    """Where a node's own coordinates are in the scene, at every moment."""
    return sheeted(node.read_world(k) for k in (0, 1, 4, 5, 12, 13))


def begins_at(node, *said, **how) -> tuple:
    """Where they are as the film begins."""
    return _paint._scene_from_local(node, *said, sheet=True, **how)


def sheeted(values) -> tuple:
    """What is read of where things are in the world, on the sheet that each lies on."""
    values = tuple(values)
    said = iter(X.replace_leaves([v for v in values if is_expr(v)], on_its_card))
    return tuple(next(said) if is_expr(v) else v for v in values)


def _live(at) -> tuple:
    """Where an object is at every moment."""
    return tuple(fold(v) for v in sheeted(place_of(at, live=True)))


def on_sheet(points, node, number: Callable) -> np.ndarray:
    """The places (x, y) that some of a node's are on its sheet, as the film begins."""
    p = np.array([[number(v) for v in q] for q in points]).reshape(-1, 3)
    if len(p) and node is not None and (card := _card_above(node)) is not None:
        world = np.reshape([number(card.read_world(k)) for k in range(16)], (4, 4))
        if abs(np.linalg.det(world[:3, :3])) > 1e-18:  # else the card has no size yet
            p = (p - world[3, :3]) @ np.linalg.inv(world[:3, :3])
    return p[:, :2]


def _solid(m) -> np.ndarray:
    """What a map does to places (x, y, z, 1) of the space."""
    a, b, c, d, e, f = m
    return np.array([[a, c, 0, e], [b, d, 0, f], [0, 0, _size(m), 0], [0, 0, 0, 1]], float)


def _row(m, row) -> list | np.ndarray:
    """A row over places, over those that `m` takes them to."""
    back = np.linalg.inv(_solid(m))
    if not any(map(is_expr, row)):
        return np.asarray(row, float) @ back
    return [functools.reduce(add, (mul(v, float(back[j, k])) for j, v in enumerate(row))) for k in range(4)]


def _rows(m, rows: np.ndarray) -> np.ndarray:
    """Three rows that say where a place is drawn, for places and drawing both as `m` takes them."""
    a, b, c, d, e, f = m
    return np.array([a * rows[0] + c * rows[1] + e * rows[2], b * rows[0] + d * rows[1] + f * rows[2], rows[2]]) @ np.linalg.inv(_solid(m))


def _sheet(parent, m, plane, rows, numbers) -> FormNode:
    """A plane as what a caster stands in, with where its places are drawn, written in `parent`, whose own coordinates `m` takes those of the numbers to."""
    parent.add(form := FormNode([FormPiece("plane", (0, 1))], [tuple(_row(m, plane)), *(tuple(map(float, row)) for row in _rows(m, rows)), tuple(numbers)]))
    return form


def maps_of(node) -> tuple:
    """What takes a lit shape's own coordinates to the drawing's as it was lit, and to the scene's as the film begins, and the first of these to the second."""
    place = begins = node.lit.now(node)
    try:
        begins = begins_at(node)
    except (NotImplementedError, ValueError):  # a layout puts it somewhere, and what stands there with it
        pass
    if _size(begins) < 1e-6 * _size(place):  # it grows out of nothing, and is worked out as it was lit
        begins = place
    goes = _paint._through(begins, _paint._inverse(place))
    return place, begins, STILL if np.allclose(goes, STILL, atol=1e-12) else goes


# -- where a lit shape lies -------------------------------------------------------------------------------------------------
class Floor:
    """A lit shape that is a surface in a space, be it a floor or a wall; without a `node` the scene itself, a ground of which nothing drawn is lit.

    `place` takes its own coordinates to the drawing's as that was lit, where the numbers of its ground are, `begins` to the scene's as the film begins,
    and `goes` what the first gives to what the second does."""

    def __init__(self, node, space: Space):
        self.node, self.space = node, space
        self.place, self.begins, self.goes = (STILL,) * 3 if node is None else maps_of(node)
        self.inner = _paint._inverse(self.place)
        eye = space.eye
        #: Who sees it as the film begins.
        self.eye = Eye(*applied(self.goes, eye.x, eye.y), eye.k / _size(self.goes))

    @property
    def surface(self) -> Surface:
        return self.node.lit.form.surface

    def holds(self, at) -> bool:
        """Whether it is drawn over a place of its drawing."""
        lit = self.node.lit
        turns = 0
        for p in lit.body.lines[lit.k]:
            q = np.roll(p, -1, 0)
            up = (p[:, 1] > at[1]) != (q[:, 1] > at[1])
            with np.errstate(all="ignore"):
                past = up & (at[0] < p[:, 0] + (at[1] - p[:, 1]) * (q[:, 0] - p[:, 0]) / (q[:, 1] - p[:, 1]))
            turns += int(np.where(q[past, 1] > p[past, 1], 1, -1).sum())
        return bool(turns % 2 if lit.body.evenodd[lit.k] else turns)

    def back(self, points: np.ndarray) -> np.ndarray:
        """Places of the scene as the film begins, in the drawing."""
        return np.stack(_undo(self.goes, points[:, 0], points[:, 1]), 1)

    def seen(self, at) -> tuple:
        """Where an object is in the drawing at every moment, as seen from here, and a place stays where it is."""
        if not isinstance(at, Mobject):
            return place_of(at)
        return applied(self.place, *_undo(_now(self.node), *_live(at))) if self.node is not None else _live(at)

    def began(self, plane: Plane) -> Plane:
        """A plane of its space as the film begins."""
        row = _row(self.goes, plane.row)
        return Plane(row[:3] / np.linalg.norm(row[:3]), float(row[3] / np.linalg.norm(row[:3])))


# -- what stands there ----------------------------------------------------------------------------------------------------
@dataclass(eq=False)
class Thing:
    """What `casts=` names, as one: its `shapes`, the drawn `points` of their outlines as it was named, and `lies`, the filled ones, each with how it
    lies (`Lit`). `kept`: what is worked out of these serves every copy."""

    shapes: tuple
    points: np.ndarray
    lies: tuple = ()
    kept: dict = field(default_factory=dict)

    def under(self, memo: dict) -> Thing:
        return replace(self, shapes=tuple(memo.get(id(m), m) for m in self.shapes), lies=tuple((memo.get(id(n), n), on) for n, on in self.lies))


def things(handles, lies: Callable) -> list[Thing]:
    """What `casts=` names, each as one."""
    from palladion.rig.reads import beginning

    out = []
    for h in handles:
        shapes = _drawn(h.get_family())
        with beginning() as number:
            points = [p for _, p in outlines(shapes, number)]
        if not points:
            raise ValueError(f"casts= names what throws a shadow, and {h!r} has no outline")
        out.append(Thing(shapes, np.vstack(points), lies(h)))
    return out


def _drawn(family) -> tuple:
    return tuple(m for m in family if m.node is not None and not isinstance(m, Place))


def outlines(shapes, number: Callable) -> list[tuple]:
    """The places all along what each of some shapes draws, in the scene, those that draw nothing left out."""
    from palladion.mobject.vmobject import VMobject

    t = np.linspace(0, 1, 33)[:, None]  # so fine that a round thing rests on its lowest place, and on no edge
    curve = np.hstack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3])
    out = []
    for m in shapes:
        if m._owns_members() and m._submobjects:
            continue
        p = on_sheet(m._own_points(), m.node, number)
        if isinstance(m, VMobject) and len(p) % 4 == 0 and m._base_box("points") is None:  # four to a curve, of which two aren't on it
            p = np.einsum("tk,nkd->ntd", curve, p.reshape(-1, 4, 2)).reshape(-1, 2)
        if len(p):
            out.append((m, p))
    return out


def _hull(points: np.ndarray) -> np.ndarray:
    """The corners of what a thread round some places holds."""
    from scipy.spatial import ConvexHull, QhullError

    try:
        return points[ConvexHull(points).vertices]
    except (QhullError, ValueError):  # they lie on a line, or there are too few
        return points


def rests(points: np.ndarray) -> np.ndarray:
    """Where a thing touches a ruler under it: one drawn place, or the two ends of the edge of its hull that is under its middle."""
    p = points[np.lexsort((points[:, 1], points[:, 0]))]
    under: list = []
    for q in p:  # the lower hull, from the left
        while len(under) > 1 and (under[-1] - under[-2]) @ ((q - under[-2])[1], -(q - under[-2])[0]) <= 1e-12:
            under.pop()
        under.append(q)
    middle = (p[0, 0] + p[-1, 0]) / 2
    for a, b in zip(under, under[1:]):
        if a[0] <= middle <= b[0] and b[0] - a[0] > .08 * np.ptp(p, 0).max():
            return np.array([a, b])
    return points[points[:, 1].argmin()][None]


class Standing:
    """A thing as the film begins: where its outlines are then, how large it is, what was said of where it stands (`Stand`), and its `parts`, the nodes that draw
    it by how clear each is, None for those that aren't."""

    def __init__(self, thing: Thing, number: Callable):
        self.thing, self.number = thing, number
        self.nodes = tuple(m.node for m in thing.shapes)
        self.key = tuple(map(id, self.nodes))
        self.said = next((n.__dict__["stood"] for n in self.nodes if n.__dict__.get("stood") is not None), None)
        self.points = self._places(thing.shapes)
        #: Whether that is known, and there is anything of it; else it is taken as it was named.
        self.there = bool(self.points)
        self.points = self.points or [(None, thing.points)]
        #: What has the lowest places, and all of it that a ruler can touch.
        self.rest = self.points
        if self.there and self.said is not None and not self.said.foot and set(map(id, self.said.drawing)) != set(map(id, thing.shapes)):  # a part of what stands
            self.rest = self._places(self.said.drawing) or self.points
        self.hull = _hull(np.vstack([p for _, p in self.rest]))
        self.size = float(max(np.ptp(np.vstack([p for _, p in self.points]), 0).max(), 1e-6))
        parts: dict = {}
        for n in self.nodes:
            if n.KIND in (fb.NodeKind.Group, fb.NodeKind.FlexContainer, fb.NodeKind.GridContainer):
                continue
            clear = n.__dict__.get("clear", 0.0)
            clear = None if not is_expr(clear) and clear == 0 else clear
            parts.setdefault(id(clear) if is_expr(clear) else clear, (clear, []))[1].append(n)
        self.parts = sorted((parts or {None: (None, [self.nodes[0]])}).values(), key=lambda p: p[0] is not None)

    def _places(self, shapes) -> list:
        try:
            out = outlines(shapes, self.number)
        except (NotImplementedError, TypeError, ValueError):  # a layout places it, and what it stands on with it
            return []
        gone = out and np.ptp(np.vstack([p for _, p in out]), 0).max() < 1e-6 * np.ptp(self.thing.points, 0).max()  # it grows out of nothing
        return [] if gone else out


class Sheet:
    """The upright plane that a thing stands in, as a `floor` sees it: a Form in that for each lamp and part of it as a caster, and one for it as what is
    lit. `floors`: what is drawn on the same ground, in the order of painting."""

    def __init__(self, floor: Floor, thing: Standing, floors: list[Floor]):
        self.floor, self.thing, space = floor, thing, floor.space
        said = thing.said if thing.said is not None and alike(thing.said.on.ground.space(), space) else None
        if said is not None and said.foot:
            on = said.on
            places = [floor.seen(f) for f in said.foot]
            began = [self._at(f, was) for f, was in zip(said.foot, said.began)]
        else:
            began = [tuple(map(float, p)) for p in rests(floor.back(thing.hull) if thing.there else thing.hull)]
            low = np.mean(began, 0)
            here = np.array([applied(floor.goes, *low)])  # in the scene: each that it may lie on has gone its own way
            if said is not None:
                on = said.on
            else:
                under = next((f.surface for f in reversed(floors) if f.surface.is_level and alike(f.space, space) and f.holds(f.back(here)[0])), None)
                on = under or (floor.surface if floor.surface.is_level else floor.surface.ground)
            if abs(began[0][1] - began[-1][1]) < 1e-6 * thing.size:  # it faces us, wherever they go
                began = [tuple(map(float, low))]
            places = began if len(began) == 1 else [self._goes(p) for p in began]
        places, began = ([on.drawn(*p) for p in some] for some in (places, began))
        #: How far before the picture it is, and as the film begins.
        self.z, self.began = fold(sum(p[2] for p in places) / len(places)), float(np.mean([p[2] for p in began]))
        middle, front = [fold(sum(p[k] for p in places) / len(places)) for k in range(3)], [float(v) for v in space.front]
        lean = 0.0  # how much deeper it goes for each unit to the right: as its feet do, less where these come together
        if len(places) == 2:
            along, deep = places[1][0] - places[0][0], sum(f * (q - p) for f, p, q in zip(front, *places))
            size = thing.size / _size(floor.goes)
            lean = fold(X.clip(along * deep / (along * along + (.1 * size) ** 2), -math.tan(TURNS), math.tan(TURNS)))
        long = fold(X.sqrt(1 + lean * lean))
        n = [fold(v / long) for v in (front[0] - lean, front[1], front[2])]
        self.plane = (*n, fold(-sum(a * b for a, b in zip(n, middle))))
        self.forms: dict = {}
        self._stood = None

    def _at(self, foot, was: tuple) -> tuple:
        """Where what touches the ground is as the film begins."""
        if isinstance(foot, Mobject) and not self.thing.there:
            return was
        if isinstance(foot, Mobject):
            try:
                was = tuple(self.thing.number(v) for v in _live(foot))
            except (NotImplementedError, ValueError):  # not known then
                pass
            return tuple(map(float, self.floor.back(np.array([was]))[0]))
        return tuple(self.thing.number(v) for v in place_of(foot))

    def _goes(self, at: tuple) -> tuple:
        """Goes sideways as the shape does that is there, and keeps its height: one who walks past sets each foot on its own line, and in a jump leaves
        the ground."""
        was = applied(self.floor.goes, *at)
        m, _ = min(self.thing.rest, key=lambda s: np.hypot(*(s[1] - was).T).min())
        if m is None:
            return at
        try:
            return fold(self.floor.seen(m)[0] - self._at(m, (math.nan, 0.0))[0] + at[0]), at[1]
        except (NotImplementedError, ValueError):  # nobody can say where it is
            return at

    def write(self, lamps, shadow) -> None:
        """Writes the Forms in which each part of it takes these lamps, `shadow` how much of them."""
        floor = self.floor
        crisp = CRISP * self.thing.size / _size(floor.begins)
        for lamp in lamps:
            for k, (clear, _) in enumerate(self.thing.parts):
                self.forms[id(lamp), k] = _sheet(floor.node, floor.inner, self.plane, floor.space.eye.rows,
                                                 (1.0, crisp, lamp.spreads, 0.0) if clear is None else (shadow, crisp, lamp.spreads, clear))

    def stood(self, root) -> FormNode | None:
        """Where the thing is for the light on itself; None in the picture's own plane."""
        if not is_expr(self.z) and abs(self.z) < 1e-9:
            return None
        if self._stood is None:
            inner, eye = self.floor.inner, self.floor.space.eye
            size = _size(inner)
            (root if self.floor.node is None else self.floor.node).add(made := FormNode([FormPiece("plane", (0, 1))], [
                (0.0, 0.0, 1.0, fold(-self.z * size)), (*applied(inner, eye.x, eye.y), eye.k / size, 0.0)]))
            self._stood = made
        return self._stood


class Shadow:
    """What a thing throws, wherever it falls: its round limbs, and the picture of each part, softer and softer. `there`: the nodes that are seen at some time; what isn't
    throws nothing. `drawn` gives the node that a picture of some nodes is of, and how large its lengths are in the scene."""

    def __init__(self, root, thing: Standing, there: set, drawn: Callable, limbs: Callable):
        self.root, self.size = root, thing.size
        self.parts = [(k, clear, nodes) for k, (clear, some) in enumerate(thing.parts) if (nodes := [n for n in some if id(n) in there and _shows(n)])]
        self.limbs = limbs(thing.thing, {id(n) for clear, some in thing.parts if clear is None for n in some}, there) if any(clear is None for _, clear, _ in self.parts) else []
        self.drawn = {k: drawn(nodes, thing.nodes if len(thing.parts) == 1 else (), clear is not None) for k, clear, nodes in self.parts}
        self.pictures: dict = {k: [] for k in self.drawn}

    def _soft(self, k: int, clear: bool, count: int) -> list:
        """The pictures of the k-th part, each blurred twice as wide as the one before."""
        node, own = self.drawn[k]
        had = self.pictures[k]
        while len(had) < count:
            self.root.add(picture := SoftPicture(node, tinted=not clear, mix="linear" if clear else "srgb"))
            picture.blur_sigma = (CRISP * self.size * 2 ** len(had) / own,) * 2
            had.append(picture)
        return had[:count]

    def on(self, sheet: Sheet, lamps, most: Callable) -> list[FormCaster]:
        """What takes the lamps from the floor of that sheet; `most`: the most that the edge of a lamp's shadow gains for each unit."""
        out = [replace(c, stands=sheet.forms[id(lamps[0]), self.parts[0][0]]) for c in self.limbs]
        for lamp in lamps:
            count = min(max(math.ceil(math.log2(max(most(lamp), 1e-6) * SOFTENS / CRISP)), 0) + 1, LEVELS)
            for k, clear, _ in self.parts:
                first, *softer = self._soft(k, clear is not None, count)
                out.append(FormCaster(first.source, picture=first, softer=tuple(softer), lamp=lamp._lamp, shadow=clear is None, stands=sheet.forms[id(lamp), k]))
        return out


def _shows(node) -> bool:
    """Whether anything is ever drawn of a node: a mark for a foot may have no fill."""
    never = lambda name: node.base(name) == 0 and not node.clips(name) if not is_expr(node.base(name)) else False  # noqa: E731
    return not isinstance(node, _Path2D) or not (never("fill_opacity") and (never("stroke_width") or never("stroke_opacity")))


def pictured(outlined: Callable, nodes: list, every: tuple, colours: bool) -> tuple:
    """The node that the picture of what draws a thing, `nodes`, is of, its outline or with its `colours`, and how large its lengths are in the scene. `every`: all the
    nodes of the thing, or none where these are a part of it."""
    from palladion.rig import joined

    paths = [n for n in nodes if isinstance(n, _Path2D)]
    top = nodes[0] if len(nodes) == 1 else next((n for n in every if all(_holds(n, m) for m in nodes)), None)
    ways = (joined.shown,) if colours else (joined.flat, joined.shown)  # as it is, where nobody joins shapes here
    had = next((got[0] for how in ways if (got := outlined(paths, how)) is not None), None) if paths and (len(paths) == len(nodes) or top is None) else None
    if (node := had or top) is None:  # an image, or what is cut by a mask or placed by a layout
        raise NotImplementedError(f"casts=: {_paint._named(nodes[0])} and what is named with it are not one drawing: put them in one, `P.Layer(...)`" if every else
                                  f"casts=: {_paint._named(nodes[0])} isn't as clear as the rest of a drawing that a mask or a layout keeps in one: name them apart, "
                                  "`casts=[bottle, label]`")
    return node, own_size(node)


def own_size(node) -> float:
    """How large a node's own lengths are in the scene as the film begins."""
    try:
        size = _size(begins_at(node))
    except (NotImplementedError, ValueError):  # not known then
        size = 0.0
    return size if size > 1e-9 else max(_size(begins_at(node, placed=False)), 1e-9)


def _holds(top, node) -> bool:
    while node is not None and node is not top:
        node = node.parent
    return node is not None


# -- a lamp over a place of the ground ------------------------------------------------------------------------------------
def hang(lamp, floors: list[Floor], middle: tuple, number: Callable) -> tuple | None:
    """Puts a lamp of a ground where it is in that space, by its drawn `middle` in its own coordinates, and gives where that is in the scene as the film begins, None
    if that isn't known. It goes with the first of the `floors` that it lights, and its reach is in the lengths of that."""
    over, node = lamp.over, lamp.front.node
    space = over.ground.space()
    floor = next((f for f in floors if alike(f.space, space)), None) or Floor(None, space)
    hung = node.__dict__.get("hung")

    def put(own: tuple, of: tuple, foot, front) -> tuple:
        """Where the light is, and its drawn middle, by the maps of the lamp and of the floor to the scene."""
        at = applied(floor.place, *_undo(of, *applied(own, *middle)))
        if foot is not None:
            front = over.ground.drawn(*foot)[2] + over.leans * (at[1] - foot[1])
        return at, fold(front)

    def out(own: tuple, of: tuple, at: tuple, z) -> tuple:
        x, y, _ = space.eye.at(*at, z)
        return (*applied(of, *_undo(floor.place, x, y)), z * _size(floor.inner) * _size(of))

    own, of = _now(lamp.node), STILL if floor.node is None else _now(floor.node)
    at, front = put(own, of, None if hung is None else floor.seen(hung.at), lamp.front.value)
    if hung is not None:
        node.value = (front, 0.0)
        node.__dict__["hung"] = hung
    x, y, z = out(own, of, at, lamp.front.value)
    long = X.maximum(_size(own), 1e-9)
    lamp._lamp.translation = (*_undo(own, x, y), fold(z / long))
    if floor.node is not None:  # its light reaches as far in a room that has grown small
        lamp._lamp.reach = fold(lamp.reach.value * _size(floor.inner) * _size(of) / long)
    try:
        own, foot = begins_at(lamp.node), None
        if hung is not None:
            foot = tuple(number(v) for v in _live(hung.at))
            if isinstance(hung.at, Mobject):
                foot = tuple(map(float, floor.back(np.array([foot]))[0]))
        at, front = put(own, floor.begins, foot, None if foot is not None else number(node.base("value")[0]))
        return tuple(map(float, out(own, floor.begins, at, front)))
    except (NotImplementedError, ValueError):
        return None


# -- what a lamp shines through --------------------------------------------------------------------------------------------
@dataclass
class Lights:
    """A shape that a lamp lights, as the film begins: the plane it lies in, if it does in one, and whether it is drawn over a place; and the `places` of its
    outline, as far away as they are."""

    places: np.ndarray
    plane: Plane | None = None
    holds: Callable | None = None


def grown(screen) -> tuple:
    """How much larger what a lamp shines through is than as it was drawn, by what follows a value or is played: as the film begins, and at every moment."""
    node = next((m.node for m in screen.get_family() if isinstance(m.node, _Path2D)), None)
    if node is None:
        return 1.0, 1.0
    drawn = max(_size(begins_at(node, placed=False)), 1e-9)
    return own_size(node) / drawn, fold(_size(_now(node)) / drawn)


def lit_places(floor: Floor, points: np.ndarray) -> Lights:
    """What of a floor a lamp lights, of which some `points` of its drawing are the outline."""
    form, eye = floor.node.lit.form, floor.space.eye
    p = np.array([form.plane.drawn(eye, *map(float, q)) for q in points])
    small = 1 - eye.k * p[:, 2]
    p = p[small <= max(FAR, small.min())]
    return Lights(np.column_stack([*applied(floor.goes, p[:, 0], p[:, 1]), p[:, 2] * _size(floor.goes)]), floor.began(form.plane),
                  lambda at: floor.holds(floor.back(np.array([at]))[0]))


def shone(root, lamp, at: tuple, screen, away: Plane | None, eye: Eye, points: np.ndarray, soft, blurs, lit: list[Lights], plain: bool, made: dict) -> tuple[Callable, dict]:
    """What stands before a lamp in a space, all of it as the film begins. `at`: where the lamp is, or its direction. `away`: the plane that the screen stands in where
    that was said by a surface. `lit`: what the lamp lights, in the order of painting. `soft`: how wide the edge of the light is as drawn, and `blurs` how wide that is at every moment. Gives how it is written in a node
    whose own coordinates a map takes to the scene's, and what else the caster is of. `made` keeps the pictures for others."""
    middle = (points.min(0) + points.max(0)) / 2 if len(points) else np.zeros(2)
    L = np.array([*at, 0.0 if lamp.far else 1.0], float)
    if lamp.far:
        L /= np.linalg.norm(L[:3])
    towards = lambda p: L[:3] if lamp.far else L[:3] - p  # noqa: E731
    places = np.vstack([on.places for on in lit])
    if away is not None:  # it stands in what is drawn there
        sheet, rows, height = away, eye.rows.copy(), 0.0
        at = np.array(away.drawn(eye, *map(float, middle)))
        v = -unit(towards(at))
        ways = [-(on.plane.n @ at + on.plane.r) / (on.plane.n @ v) for on in lit if on.plane is not None and abs(on.plane.n @ v) > 1e-6]
        way = min((w for w in ways if w > 1e-3), default=1.0)
    else:
        on = next((on.plane for on in reversed(lit) if on.plane is not None and on.holds(middle)), PICTURE)
        if abs(on.row @ L) < .02 * (1 if lamp.far else np.linalg.norm(L[:3])):  # its light goes along that
            on = PICTURE if abs(L[2]) > .02 else Plane(unit(L[:3]), 0.0)
        at = np.array(on.drawn(eye, *map(float, middle)))
        v = unit(towards(at))
        if screen.away is None:  # before all that the lamp lights
            ways = (places - at) @ v
            if lamp.far:
                way = float(ways.max()) + max(float(np.ptp(points, 0).max()) if len(points) else 1.0, .5)
            else:  # and nearer to it than half of the way
                long = float(np.linalg.norm(L[:3] - at))
                way = max(.5 * long, float(ways[ways < .85 * long].max(initial=0.0)) + .05 * long)
        else:
            if v[2] <= 0:
                raise SceneInvalid("away= is how far before the picture it stands, and this lamp's light comes from behind that: leave it out, or say "
                                   "what it stands in, `away=ground.wall(...)`", lamp.node.site)
            way = max((screen.away - at[2]) / v[2], .05)
            if not lamp.far and way >= np.linalg.norm(L[:3] - at):
                raise SceneInvalid(f"what a lamp shines through stands between it and what it lights: away={screen.away:g} isn't before this lamp", lamp.node.site)
        sheet = Plane(v, -float(v @ (at + way * v)))
        rows, height, at = eye.rows @ ((on.row @ L) * np.eye(4) - np.outer(L, on.row)), 1.0, at + way * v
    here = np.array([*at, 1.0])
    # As large there as it is drawn, so that a length of the drawing is one of the sheet over the third row's number.
    a = unit(np.cross(sheet.n, (0.0, 1.0, 0.0) if abs(sheet.n[1]) < .9 else (1.0, 0.0, 0.0)))
    seen, under = rows[:2] @ here, float(rows[2] @ here)
    J = np.array([(rows[:2, :3] @ u * under - seen * (rows[2, :3] @ u)) / under ** 2 for u in (a, np.cross(sheet.n, a))])
    grows = max(abs(float(np.linalg.det(J))) ** .5, 1e-9)
    rows = rows / (under * grows)
    wide = soft / grows
    # How far the light comes from it to each of the places, beside the way to where it is as soft as was said.
    to = np.broadcast_to(L[:3], places.shape) if lamp.far else L[:3] - places
    leans = np.abs(to @ sheet.n) / np.maximum(np.linalg.norm(to, axis=1), 1e-9)
    ways = np.abs(places @ sheet.n + sheet.r) / np.maximum(leans, .05) / max(way, 1e-6)
    low = 2.0 ** math.floor(math.log2(max(float(ways.min(initial=1.0)), .1)))
    count = min(max(math.ceil(math.log2(max(float(ways.max(initial=1.0)) / low, 1))), 0) + 1, 5)
    soft_ones = []
    for k in range(count):
        if (blur := low * 2 ** k) not in made:
            root.add(picture := SoftPicture(screen.node, tinted=plain, mix="srgb" if plain else "linear"))
            picture.blur_sigma = (blurs * blur,) * 2
            made[blur] = picture
        soft_ones.append(made[blur])

    def write(node, m: tuple) -> FormNode:
        inner = _paint._inverse(m)
        return _sheet(node, inner, sheet.row, rows, (1.0, wide * .05 * _size(inner), wide * (1 / max(way, 1e-6)), 0.0))

    return write, dict(node=screen.node, picture=soft_ones[0], softer=tuple(soft_ones[1:]), height=height, lamp=lamp._lamp, inverse=screen.word == "through")
