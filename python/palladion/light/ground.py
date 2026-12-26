"""The space that a drawing shows, for the light on it (C2, docs/doperpowers/specs/2026-12-26-c2-ground.md): the ground as it is
drawn, walls and levels in it, and the sheets in which what throws a shadow or gives a lamp's light a shape stands there.

A place of it is (x, y, z), z towards us from the picture's own plane, in the scene's units. It is seen by an eye 1 / `k` before that
plane, over the place `e` of the picture; `k` is 0 for one infinitely far."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.core import FormCaster, FormPiece, SoftPicture
from palladion.core import Form as FormNode
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr
from palladion.mobject.effects import _number
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold, is_expr
from palladion.paint import node as _paint

from . import Flat  # which is there by then

#: How far before the picture the eye is by itself: a wide lens, as interiors and streets are drawn with.
EYE = 10.0
#: How much wider the edge of a shadow is for each unit it has come, a Gaussian's width.
SPREADS = .04
#: And how wide it is where the thing stands, of how large the thing is.
CRISP = .0015
#: The most that a thing whose feet are drawn at two depths is turned by them.
TURNS = math.radians(45)
#: Up to how many times how large the thing is its shadow goes on getting softer, and the most pictures there are of it for that.
SOFTENS, LEVELS = 3.0, 7


def _unit(v) -> np.ndarray:
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


class Eye:
    """Who looks at the space: where a place of it is drawn, and what is drawn at a place."""

    def __init__(self, x: float, y: float, k: float):
        self.x, self.y, self.k = x, y, k
        #: Rows that take a place (x, y, z, 1) to where it is drawn, times and beside what that is over.
        self.rows = np.array([[1, 0, -k * x, 0], [0, 1, -k * y, 0], [0, 0, -k, 1]], float)

    def at(self, x, y, z) -> tuple:
        """The place `z` before the picture that is drawn at (x, y), all of them numbers or expressions."""
        return (x - z * self.k * (x - self.x), y - z * self.k * (y - self.y), z) if self.k else (x, y, z)

    def to(self, p: np.ndarray) -> np.ndarray:
        """From a place towards the eye."""
        return _unit((self.x - p[0], self.y - p[1], 1 / self.k - p[2])) if self.k else np.array([0.0, 0.0, 1.0])


@dataclass(frozen=True)
class Plane:
    """The places p with n . p + r = 0, `n` of length 1."""

    n: np.ndarray
    r: float

    def drawn(self, eye: Eye, x, y) -> tuple:
        """What of it is drawn at a place, a number or an expression each."""
        (a, b, c), k = map(float, self.n), eye.k
        under = c - k * (a * (x - eye.x) + b * (y - eye.y)) if k else c
        if not is_expr(under):  # past its horizon it is as far as can be
            under = math.copysign(max(abs(under), 1e-6), under if self._faces(eye) > 0 else -1)
        return eye.at(x, y, -(a * x + b * y + self.r) / under)

    def _faces(self, eye: Eye) -> float:
        return float(self.n @ (eye.x, eye.y, 1 / eye.k)) + self.r if eye.k else float(self.n[2])

    @property
    def row(self) -> np.ndarray:
        return np.array([*self.n, self.r])


#: The picture's own.
PICTURE = Plane(np.array([0.0, 0.0, 1.0]), 0.0)


class Surface(Flat):
    """The form of a plane in the space that a drawing shows (`P.Ground`)."""

    def __init__(self, ground, plane: Plane):
        super().__init__()
        if abs(plane._faces(ground.eye)) < 1e-6:
            raise ValueError("this is seen from its edge, and nothing is drawn on it")
        self.ground, self.plane = ground, plane if plane._faces(ground.eye) > 0 else Plane(-plane.n, -plane.r)

    def _on(self, node, place, body, k: int) -> FormNode:
        return paint_form(self.plane, self.ground.eye, _paint._inverse(place))

    def drawn(self, x, y) -> tuple:
        """The place of it that is drawn at (x, y)."""
        return self.plane.drawn(self.ground.eye, x, y)

    @property
    def level(self) -> bool:
        return abs(float(self.plane.n @ self.ground.up)) > .999


def paint_form(plane: Plane, eye: Eye, inner: tuple) -> FormNode:
    """A plane as what a shape is lit by, whose own coordinates `inner` takes the scene's to."""
    a, b, c, d, e, f = inner
    size = abs(a * d - b * c) ** .5
    n = np.array([*(np.linalg.inv(np.array([[a, b], [c, d]])) @ plane.n[:2]), plane.n[2] / size])
    r, long = plane.r - n[0] * e - n[1] * f, np.linalg.norm(n)
    return FormNode([FormPiece("plane", (0, 1))], [(*map(float, n / long), float(r / long)),
                                                  (a * eye.x + c * eye.y + e, b * eye.x + d * eye.y + f, eye.k / size, 0.0)])


@dataclass(frozen=True)
class Under:
    """How far before the picture a lamp is whose drawn place is straight above a place of the ground (`P.Ground.under`)."""

    ground: object
    z: object


@dataclass(frozen=True)
class Glass:
    """A thing for `casts=` whose shadow has its colours, `clear` of the light coming through where nothing but its colour takes it."""

    thing: Mobject
    clear: object = .8

    def __post_init__(self):
        if not isinstance(self.thing, Mobject):
            raise TypeError(f"P.Glass({self.thing!r}): it is an object that throws a coloured shadow")
        object.__setattr__(self, "clear", _number("how clear a glass is", self.clear))


def _place(at, live: bool) -> tuple:
    """A place of the picture, of an object where it now is, or at every moment."""
    if isinstance(at, Mobject):
        return tuple(fold(v) for v in tuple((at.live if live else at).get_center())[:2])
    x, y = tuple(at)[:2]
    return x, y


class Ground(Surface):
    """Level ground as it is drawn: `y` is where what stands in the picture's own plane has its feet, and `horizon` how high the
    eye looks from, where the ground would end if nothing stood on it, or the place where the floor's lines that go straight away
    from us meet. `eye` is how far before the picture that is: more makes the floor deeper for the same drawing. `tilt` in
    place of a horizon: seen from above at that angle from infinitely far, as a map or an isometric town is.

    It is a form as `P.Flat` is, `floor.set_light(moon, form=ground, casts=girl)`, and has those of what stands on it: `ground.wall(y)`,
    whose foot is drawn at that height, and `ground.level(h)`, a table so high."""

    def __init__(self, y, horizon=None, eye=EYE, *, tilt=None):
        for name, v in (("the ground's height", y), ("its horizon", horizon), ("the eye's distance", eye), ("the tilt", tilt)):
            if any(is_expr(c) for c in (v if isinstance(v, (tuple, list)) else (v,))):
                raise NotImplementedError(f"{name} doesn't change yet: the eye stands still while the lamps and the things on the ground move")
        if (horizon is None) == (tilt is None):
            raise ValueError("a ground is seen towards a horizon, `P.Ground(-2.5, horizon=1)`, or from above, `P.Ground(-2.5, tilt=30*P.DEGREES)`: say one of the two")
        if tilt is not None:
            if not 0 < tilt <= math.pi / 2:
                raise ValueError(f"a ground is seen from above, at an angle over 0 and up to 90 degrees, not {math.degrees(tilt):g}")
            self.eye, self.up, self.front = Eye(0.0, 0.0, 0.0), np.array([0, math.cos(tilt), math.sin(tilt)]), np.array([0, -math.sin(tilt), math.cos(tilt)])
        else:
            x, high = tuple(horizon)[:2] if isinstance(horizon, (tuple, list, np.ndarray)) else (0.0, horizon)
            if not high > y:
                raise ValueError(f"the eye looks from above the ground: its horizon is drawn above {y:g}, not at {high:g}")
            if not eye > 0:
                raise ValueError(f"the eye is before the picture, more than 0, not {eye:g}")
            self.eye, self.up, self.front = Eye(float(x), float(high), 1 / float(eye)), np.array([0.0, 1.0, 0.0]), np.array([0.0, 0.0, 1.0])
        self.foot = np.array([0.0, float(y), 0.0])
        super().__init__(self, Plane(self.up, -float(self.up @ self.foot)))

    def _through(self, normal, at) -> Surface:
        n = _unit(normal)
        return Surface(self, Plane(n, -float(n @ np.asarray(at, float))))

    def wall(self, foot, turn: float = 0.0) -> Surface:
        """The wall whose foot is drawn at the height `foot`, or through the place `foot` there, turned about the upright from one that
        faces us: at 90 degrees it goes straight away from us."""
        x, y = _place(foot, False) if isinstance(foot, (tuple, list, np.ndarray, Mobject)) else (self.eye.x, foot)
        if self.eye.k and not y < self.eye.y:
            raise ValueError(f"a wall stands on the ground, and its foot is drawn below the horizon at {self.eye.y:g}, not at {y:g}")
        return self._through(math.cos(turn) * self.front + math.sin(turn) * np.array([1.0, 0, 0]), self.drawn(float(x), float(y)))

    def level(self, height: float) -> Surface:
        """What is level so high over the ground, a table or a stair; a ceiling."""
        return self._through(self.up, self.foot + self.up * height)

    def under(self, foot) -> Under:
        """`front=` of a lamp that hangs or stands straight above a place of the ground, which is a place of the picture or an object."""
        return Under(self, self.drawn(*_place(foot, True))[2])

    def stands(self, thing: Mobject, at) -> Mobject:
        """Says where a thing stands on the ground, by a place or an object there, a shoe, or by two: it is followed at every moment, as
        for one who walks away from us. What throws a shadow stands by itself where its lowest places are drawn as the film begins."""
        at = tuple(at) if isinstance(at, (tuple, list)) and any(isinstance(v, (Mobject, tuple, list, np.ndarray)) for v in at) else (at,)
        if not isinstance(thing, Mobject) or not 1 <= len(at) <= 2:
            raise TypeError("ground.stands(girl, at=shoe): an object, and where it stands, a place or two")
        for node in _nodes(thing):
            node.__dict__["light_stands"] = self, at, tuple(tuple(map(_begins, _place(p, False))) for p in at)
        return thing


# -- what stands there ----------------------------------------------------------------------------------------------------
@dataclass(eq=False)
class Thing:
    """What throws a shadow on what lies in a space: the `nodes` that are drawn of it, the drawn places of its outlines as the film begins,
    and how clear it is. `lies`: the shapes in it, each with how it lies (`Lit`); `rest`: the
    places it rests on, each with the object there and the middle of that."""

    nodes: tuple
    points: np.ndarray
    clear: object = None
    lies: tuple = ()
    rest: tuple = ()

    def under(self, memo: dict) -> Thing:
        return replace(self, nodes=tuple(memo.get(id(n), n) for n in self.nodes), lies=tuple((memo.get(id(n), n), on) for n, on in self.lies),
                       rest=tuple((at, memo.get(id(m), m), x) for at, m, x in self.rest))

    @property
    def key(self) -> tuple:
        return self.clear is None, *map(id, self.nodes)

    @property
    def size(self) -> float:
        return float(max(np.ptp(self.points, 0).max(), 1e-6))

    def rests(self) -> np.ndarray:
        """Where it touches a ruler under it: one drawn place, or the two ends of the edge of its hull that is under its middle."""
        p = self.points[np.lexsort((self.points[:, 1], self.points[:, 0]))]
        under: list = []
        for q in p:  # the lower hull, from the left
            while len(under) > 1 and (under[-1] - under[-2]) @ ((q - under[-2])[1], -(q - under[-2])[0]) <= 1e-12:
                under.pop()
            under.append(q)
        low, high = p[0], p[-1]
        middle = (low[0] + high[0]) / 2
        for a, b in zip(under, under[1:]):
            if a[0] <= middle <= b[0] and b[0] - a[0] > .08 * self.size:
                return np.array([a, b])
        return self.points[self.points[:, 1].argmin()][None]


    def feet(self) -> list[tuple]:
        """Those places, which go sideways as what is there does and keep their height: one who walks past sets each foot on its own line, and
        in a jump leaves the ground."""
        out = []
        for (x, y), m, was in self.rest:
            if len({y for (_, y), *_ in self.rest}) == 2 and m is not None:  # else the sheet faces us, wherever they go
                try:
                    x = fold(tuple(m.live.get_center())[0] - was + x)
                except (NotImplementedError, ValueError):  # nobody can say where it is
                    pass
            out.append((x, y))
        return out


def _rest(h, points: np.ndarray, scene_points: Callable) -> tuple:
    """Where a thing rests as the film begins, with what of it is there."""
    out = []
    shapes = [(m, p) for m in h.get_family() if m.node is not None and not m._submobjects and len(p := scene_points(m))]
    for at in Thing((), points).rests():
        m, p = min(shapes, key=lambda s: np.hypot(*(s[1] - at).T).min(), default=(None, None))
        out.append((tuple(map(float, at)), m, 0.0 if m is None else float(p[:, 0].min() + p[:, 0].max()) / 2))
    return tuple(out)


def _nodes(h) -> tuple:
    return tuple(m.node for m in h.get_family() if m.node is not None)


def things(handles, scene_points: Callable, lies: Callable) -> list[Thing]:
    """What `casts=` names, each as one."""
    out = []
    for h in handles:
        clear, h = (h.clear, h.thing) if isinstance(h, Glass) else (None, h)
        if not len(points := scene_points(h)):
            raise ValueError(f"casts= names what throws a shadow, and {h!r} has no outline")
        out.append(Thing(_nodes(h), points, clear, lies(h) if clear is None else (), _rest(h, points, scene_points)))
    return out


class Sheet:
    """The upright plane that a thing stands in: a Form for it as a caster, one for it as what is lit, and how far away it is. `drawn` gives
    the node that a thing's picture is of, and how large its lengths are in the scene."""

    def __init__(self, root, thing: Thing, on, surfaces: list, drawn: Callable, limbs: Callable):
        ground, live = on.ground, thing.nodes[0].__dict__.get("light_stands")
        self.drawn, self.round = drawn, limbs
        self.root, self.eye, self.thing = root, ground.eye, thing
        if live is not None:
            ground, at, began = live
            places, base = [ground.drawn(*_place(p, True)) for p in at], ground
        else:
            rests, began = thing.feet(), [at for at, *_ in thing.rest]
            low = tuple(np.mean(began, 0))
            base = next((form for form, holds in reversed(surfaces) if form.ground is on.ground and form.level and holds(low)), on if on.level else on.ground)
            places = [base.drawn(*p) for p in rests]
        #: How far before the picture it is as the film begins.
        self.began = float(np.mean([base.drawn(*p)[2] for p in began]))
        self.ground, self.middle = ground, tuple(fold(sum(p[k] for p in places) / len(places)) for k in range(3))
        lean = 0.0  # how much deeper it goes for each unit to the right: as its feet do, less where these come together
        if len(places) == 2:
            along, deep = places[1][0] - places[0][0], sum(float(f) * (q - p) for f, p, q in zip(ground.front, *places))
            lean = fold(X.clip(along * deep / (along * along + (.1 * thing.size) ** 2), -math.tan(TURNS), math.tan(TURNS)))
        long = fold(X.sqrt(1 + lean * lean))
        self.n = tuple(fold(v / long) for v in (-lean + float(ground.front[0]), float(ground.front[1]), float(ground.front[2])))
        self.r = fold(-sum(a * b for a, b in zip(self.n, self.middle)))
        self._limbs = self._stood = self.source = None
        self.pictures: dict = {}

    def _form(self, much, crisp, gains, clear) -> FormNode:
        return caster_form(self.root, (*self.n, self.r), self.eye.rows, (much, crisp, gains, clear))

    @property
    def limbs(self) -> list[FormCaster]:
        """The round limbs of the thing, in the sheet, for what light from the side meets of it; what is clear has none."""
        if self._limbs is None:
            form = self._form(1.0, 0.0, 0.0, 0.0)
            self._limbs = [replace(c, stands=form) for c in self.round(self.thing)]
        return self._limbs

    @property
    def stood(self) -> FormNode | None:
        """Where the thing is for the light on itself; None in the picture's own plane."""
        z = self.middle[2]
        if not is_expr(z) and abs(z) < 1e-9 or not self.eye.k:
            return None
        if self._stood is None:
            self.root.add(made := FormNode([FormPiece("plane", (0, 1))], [(0.0, 0.0, 1.0, -z), (self.eye.x, self.eye.y, self.eye.k, 0.0)]))
            made.began, self._stood = self.began, made
        return self._stood

    def picture(self, lamp, shadow) -> FormCaster:
        """The thing's own picture in it, softer the farther its shadow has come."""
        if id(lamp) in self.pictures:
            return self.pictures[id(lamp)]
        size, gains = self.thing.size, lamp.spreads
        crisp = CRISP * size
        widest = max(_begins(gains) if is_expr(gains) else gains, 1e-6) * SOFTENS * size
        count = min(max(math.ceil(math.log2(max(widest / crisp, 1))), 0) + 1, LEVELS)
        clear = self.thing.clear
        self.source = self.source or self.drawn(self.thing)
        node, own = self.source
        soft = []
        for k in range(count):
            self.root.add(picture := SoftPicture(node, tinted=clear is None, mix="srgb" if clear is None else "linear"))
            picture.blur_sigma = (crisp * 2 ** k / own,) * 2
            soft.append(picture)
        out = FormCaster(node, picture=soft[0], softer=tuple(soft[1:]), lamp=lamp._lamp, shadow=clear is None,
                         stands=self._form(1.0 if clear is None else shadow, crisp, gains, 0.0 if clear is None else clear))
        self.pictures[id(lamp)] = out
        return out


def caster_form(root, plane, rows, numbers) -> FormNode:
    root.add(form := FormNode([FormPiece("plane", (0, 1))], [tuple(plane), *(tuple(map(float, row)) for row in rows), tuple(numbers)]))
    return form


def _begins(v) -> float:
    from palladion.rig.reads import as_it_begins

    return as_it_begins(v) if isinstance(v, Expr) else float(v)


def throws(sheets: list[Sheet], lamps, shadow) -> list[FormCaster]:
    """What takes the lamps from a shape that lies in a space: of each thing that stands there its limbs and its picture."""
    return [c for sheet in sheets for c in (*sheet.limbs, *(sheet.picture(lamp, shadow) for lamp in lamps))]


# -- what a lamp shines through --------------------------------------------------------------------------------------------
def shone(root, lamp, screen, points: np.ndarray, soft, lit: list, plain: bool) -> FormCaster:
    """What stands before a lamp in a space. `lit`: of each shape that the lamp lights the form if it lies in that, else None, whether it
    holds a drawn place, and the drawn places of its outline with how far each is away. `soft`: how wide the edge of the light is as
    drawn."""
    surface = screen.away if isinstance(screen.away, Surface) else None
    space = surface or next(form for form, *_ in lit if form is not None)
    eye, middle = space.ground.eye, (points.min(0) + points.max(0)) / 2 if len(points) else np.zeros(2)
    x, y, z = _stands(lamp)
    L = np.array([x, y, z, 0.0]) if lamp.far else np.array([x, y, z, 1.0])
    if lamp.far:
        L /= np.linalg.norm(L[:3])
    towards = lambda p: L[:3] if lamp.far else L[:3] - p  # noqa: E731
    places = np.vstack([p for *_, p in lit])
    if surface is not None:  # it stands in what is drawn there
        sheet, rows, height = surface.plane, eye.rows.copy(), 0.0
        at = np.array(surface.drawn(*map(float, middle)))
        v = -_unit(towards(at))
        ways = [-(f.plane.n @ at + f.plane.r) / (f.plane.n @ v) for f, *_ in lit if f is not None and abs(f.plane.n @ v) > 1e-6]
        way = min((w for w in ways if w > 1e-3), default=1.0)
    else:
        on = next((form.plane for form, holds, _ in reversed(lit) if form is not None and holds(middle)), PICTURE)
        if abs(on.row @ L) < .02 * (1 if lamp.far else np.linalg.norm(L[:3])):  # its light goes along that
            on = PICTURE if abs(L[2]) > .02 else Plane(_unit(L[:3]), 0.0)
        at = np.array(on.drawn(eye, *map(float, middle)))
        v = _unit(towards(at))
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
    a = _unit(np.cross(sheet.n, (0.0, 1.0, 0.0) if abs(sheet.n[1]) < .9 else (1.0, 0.0, 0.0)))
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
        root.add(picture := SoftPicture(screen.node, tinted=plain, mix="srgb" if plain else "linear"))
        picture.blur_sigma = (soft * (low * 2 ** k),) * 2
        soft_ones.append(picture)
    return FormCaster(screen.node, picture=soft_ones[0], softer=tuple(soft_ones[1:]), height=height, lamp=lamp._lamp, inverse=screen.word == "through",
                      stands=caster_form(root, sheet.row, rows, (1.0, wide * .05, wide * (1 / max(way, 1e-6)), 0.0)))


def _stands(lamp) -> tuple:
    """Where a lamp is as the film begins, or its direction, in the scene."""
    x, y, z = (_begins(v) for v in lamp._lamp.base("translation"))
    a, b, c, d, e, f = _paint._scene_from_local(lamp.node)  # as the engine has a lamp stand in what holds it
    x, y, z = a * x + c * y, b * x + d * y, z * abs(a * d - b * c) ** .5
    return (x, y, z) if lamp.far else (x + e, y + f, z)
