"""Where the ground of a picture is (C2 and C4, docs/doperpowers/specs/2026-12-26-c2-ground.md, 2026-12-24-c4-leaning-layers-design.md):
`P.Ground`, its walls and its levels, for whoever stands on it, lies on it or is lit on it. It says where, and nothing of light or
layers.

A place of its space is (x, y, z), z towards us from the picture's own plane, in the scene's units. It is seen by an eye 1 / `k` before
that plane, over the place (`x`, `y`) of the picture; `k` is 0 for one infinitely far."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Callable

import numpy as np

from palladion import expr as X
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold, is_expr

__all__ = ["Ground"]

#: How far before the picture a painter's eye is by itself: a wide lens, as interiors and streets are drawn with.
EYE = 10.0


def unit(v) -> np.ndarray:
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


class Eye:
    """Who looks at the space: where a place of it is drawn, and what is drawn at a place."""

    def __init__(self, x: float, y: float, k: float):
        self.x, self.y, self.k = x, y, k
        #: Rows that take a place (x, y, z, 1) to where it is drawn, times and beside what that is over.
        self.rows = np.array([[1, 0, -k * x, 0], [0, 1, -k * y, 0], [0, 0, -k, 1]], float)

    @property
    def stands(self) -> np.ndarray:
        """The place of the eye itself."""
        return np.array([self.x, self.y, 1 / self.k])

    def at(self, x, y, z) -> tuple:
        """The place `z` before the picture that is drawn at (x, y), all of them numbers or expressions."""
        return (x - z * self.k * (x - self.x), y - z * self.k * (y - self.y), z) if self.k else (x, y, z)


@dataclass(frozen=True)
class Plane:
    """The places p with n . p + r = 0, `n` of length 1."""

    n: np.ndarray
    r: float

    def drawn(self, eye: Eye, x, y) -> tuple:
        """What of it is drawn at a place, a number or an expression each."""
        (a, b, c), k = map(float, self.n), eye.k
        under = c - k * (a * (x - eye.x) + b * (y - eye.y)) if k else c
        side = 1 if self.faces(eye) > 0 else -1  # past its horizon it is as far as can be
        under = side * (X.maximum(side * under, 1e-6) if is_expr(under) else max(side * under, 1e-6))
        return eye.at(x, y, -(a * x + b * y + self.r) / under)

    def faces(self, eye: Eye) -> float:
        """How far before it the eye is; below 0 behind it."""
        return float(self.n @ (eye.x, eye.y, 1 / eye.k)) + self.r if eye.k else float(self.n[2])

    @property
    def row(self) -> np.ndarray:
        return np.array([*self.n, self.r])


@dataclass(frozen=True)
class Space:
    """Who sees a ground, and how it lies there: `up` from it, `front` towards us along it, `foot` a place of it."""

    eye: Eye
    up: np.ndarray
    front: np.ndarray
    foot: np.ndarray

    def ground(self) -> Plane:
        return self.through(self.up, self.foot)

    @staticmethod
    def through(normal, at) -> Plane:
        n = unit(normal)
        return Plane(n, -float(n @ np.asarray(at, float)))


def before(plane: Plane, space: Space, at) -> np.ndarray:
    """The place of a plane that is drawn at `at`, which is short of its horizon."""
    (a, b, c), eye, (x, y) = map(float, plane.n), space.eye, at
    if (c - eye.k * (a * (x - eye.x) + b * (y - eye.y))) * plane.faces(eye) <= 1e-9:
        raise ValueError(f"at ({x:g}, {y:g}) nothing of that plane is drawn: it is past its horizon")
    return np.array(plane.drawn(eye, x, y), float)


class Surface:
    """A plane in the space of a ground: that, a wall, a table. `plane_in` gives it for a `Space`. Of one that is found by places of it, `ways` are
    how a plan lies on it: where its (0, 0) is, and which ways its x and its y go."""

    def __init__(self, ground: Ground, plane_in: Callable[[Space], Plane], is_level: bool, ways: Callable[[Space], tuple] | None = None, said: str = ""):
        self.ground, self.plane_in, self.is_level, self.ways, self.said = ground, plane_in, is_level, ways, said
        self.is_wall = False
        #: Which way of a plan on it stays as said where the two would be read from behind: x, or else what goes up.
        self.keeps_x = False
        if ground.is_painted:
            self.plane_of(ground.space())

    def place(self, x, y=None) -> Placed:
        """What of it is drawn at (x, y), by which another surface may be found: `ground.level(at=wall.place(2, 3))`,
        `ground.through(eave, ridge, wall.place(4, 2))`."""
        return Placed(self, tuple(map(float, place(x if y is None else (x, y)))))

    def __repr__(self) -> str:
        return self.said or super().__repr__()

    def plane_of(self, space: Space) -> Plane:
        plane = self.plane_in(space)
        if abs(far := plane.faces(space.eye)) < 1e-6:
            raise ValueError("this is seen from its edge, and nothing is drawn on it")
        return plane if far > 0 else Plane(-plane.n, -plane.r)

    @property
    def plane(self) -> Plane:
        return self.plane_of(self.ground.space())

    def drawn(self, x, y) -> tuple:
        """The place of it that is drawn at (x, y)."""
        return self.plane.drawn(self.ground.space().eye, x, y)


@dataclass(frozen=True)
class Placed:
    """A place of a surface by where it is drawn."""

    on: Surface
    at: tuple

    def of(self, space: Space) -> np.ndarray:
        return before(self.on.plane_of(space), space, self.at)


@dataclass(frozen=True)
class Under:
    """How far before the picture something is that is drawn straight above a place of the ground (`P.Ground.under`): `z`, as far as that
    place, and `leans` nearer for each unit that it is drawn over `foot`, which is that place as drawn: 0 but for a ground seen from above.
    `at`: what was named there, an object or a place."""

    ground: Ground
    foot: tuple
    z: object
    leans: float = 0.0
    at: object = None


@dataclass(eq=False)
class Stand:
    """Where a drawing stands in a flat picture, written on its nodes as `stood`: on which surface, by which places or objects of the
    drawing, none for its lowest, and where those were as that was said. `drawing`: all that was said to stand so, which has the lowest."""

    on: Surface
    foot: tuple = ()
    began: tuple = field(default=())
    drawing: tuple = field(default=(), repr=False)

    def under(self, memo: dict) -> Stand:
        """It on a copy that `memo` made, whose own parts it names."""
        return Stand(self.on, tuple(place_in_copy(f, memo) for f in self.foot), self.began, tuple(memo.get(id(m), m) for m in self.drawing))


def _said(v) -> str:
    return "(" + ", ".join(f"{c:g}" for c in v) + ")" if isinstance(v, (tuple, list, np.ndarray)) else f"{v:g}" if isinstance(v, (int, float)) else repr(v)


def _across(space: Space) -> tuple:
    """The ways of a plan on what is level: to the right, and away from us."""
    return unit(np.cross(space.up, space.front)), -space.front


def _under_eye(space: Space) -> np.ndarray:
    """The eye, without its height."""
    at = space.eye.stands
    return at - space.up * float(space.up @ at)


def _painter(horizon, eye, foot: float) -> Space:
    """What a painter sees who looks level at the place `horizon` of the picture, or at (0, `horizon`), over ground whose feet are drawn `foot` over that where it is as
    far as the picture. `eye`: how far before that they are, or the two places of the horizon where lines at right angles go."""
    x, high = map(float, tuple(horizon)[:2]) if isinstance(horizon, (tuple, list, np.ndarray)) else (0.0, float(horizon))
    if isinstance(eye, (tuple, list, np.ndarray)):
        a, b = sorted(float(v[0]) if isinstance(v, (tuple, list, np.ndarray)) else float(v) for v in eye)
        if not a < x < b:
            raise ValueError(f"eye=({a:g}, {b:g}): the two places of the horizon where the sides of a house go, one on each side of x = {x:g}, which the painter looks at: "
                             "`horizon=(x, y)` says another")
        eye = math.sqrt((x - a) * (b - x))
    eye = EYE if eye is None else float(eye)
    if not eye > 0:
        raise ValueError(f"the eye is before the picture, more than 0, not {eye:g}")
    return Space(Eye(x, high, 1 / eye), np.array([0.0, 1.0, 0.0]), np.array([0.0, 0.0, 1.0]), np.array([0.0, high + foot, 0.0]))


def place(at, live: bool = False) -> tuple:
    """A place of the picture, of an object where it now is, or `live` at every moment."""
    if isinstance(at, Mobject):
        return tuple(fold(v) for v in tuple((at.live if live else at).get_center())[:2])
    x, y = tuple(at)[:2]
    return x, y


def place_in_copy(at, memo: dict):
    """What was named as a place, an object or its numbers and values, on a copy that `memo` made."""
    from palladion.mobject.copying import in_copy

    return memo.get(id(at), at) if isinstance(at, Mobject) else in_copy(tuple(at), memo)


class Ground(Surface):
    """Where the ground is of a picture that shows a room, a street, a field.

    `P.Ground(-2.6, horizon=.9)`: as it is painted. The first number is where what stands in the picture's own plane has its feet, and
    `horizon` how high the eye looks from, where the ground would end if nothing stood on it, or the place where the floor's lines that
    go straight away from us meet. `eye` is how far before the picture that is, 10 unless you say: more makes the floor deeper for the
    same drawing. `tilt=35*P.DEGREES` in place of a horizon: seen from above at that angle from infinitely far, as a map or an
    isometric town is.

    `P.Ground(below=1.6, horizon=.9)`: both. A painting whose space the camera travels through (`P.Painting`): its places are those of the picture, and its eye
    is 1.6 over the ground, which says how large all of it is. `scene.camera.stand_where_painted(ground)` puts the camera there. `eye=(-9, 12)` says how far
    away its painter was by the two places of the horizon that the sides of a house run towards.

    `P.Ground(below=1.6)`: in the world, so far under the scene's camera where it first stands; `above=3` is a ceiling. It is for
    drawings that have a distance: `boy.stand_on(ground, at=(3, 12))` stands 3 to the right of the camera and 12 ahead, `x.lay_on(ground)`
    lies there in the same numbers. It needs no `scene.add`. What lies there is lit as it lies, `floor.set_light(lamp, casts=boy)`, and his
    shadow goes over it, up the wall that stands there and over whoever else does.

    `ground.wall(y)` is a wall whose foot is drawn at that height, `ground.wall(a, to=b)` one that is seen to stand on the ground from `a` to `b`,
    `ground.level(h)` a table so high, `ground.level(at=(x, y), on=wall)` a ceiling, by a place where it meets the wall, `ground.through(p, q, r)` a roof or a
    ramp, by three of its places. Each is where a drawing may stand
    (`girl.stand_on(ground)`), and the form for the light on what is drawn there (`floor.set_light(sun, form=ground, casts=girl)`).

    What is lit there gives light to the rest. `closed`, from 0 to 1, is how much of it the walls and the ceiling send back that aren't drawn: .5 by
    itself for a room, on one of whose walls something is lit, and 0 for a field or a street."""

    def __init__(self, y=None, horizon=None, eye=None, *, tilt=None, below=None, above=None, closed=None):
        for name, v in (("the ground's height", y), ("its horizon", horizon), ("the eye's distance", eye), ("the tilt", tilt), ("the ground's height", below), ("a ceiling's height", above), ("how closed its room is", closed)):
            if any(is_expr(c) for c in (v if isinstance(v, (tuple, list)) else (v,))):
                raise NotImplementedError(f"{name} doesn't change yet: the ground stands still while lamps, things and the camera move")
        if closed is not None and not 0 <= closed <= 1:
            raise ValueError(f"P.Ground: closed= goes from 0, open all round, to 1, not {closed:g}")
        #: How much of the light the walls send back that aren't drawn; None: as what is lit there says (`light/given.py`).
        self.closed = None if closed is None else float(closed)
        painted = [name for name, v in (("the height where its feet are", y), ("tilt=", tilt), ("eye= without horizon=", eye if horizon is None else None)) if v is not None]
        #: How far it is under the camera's eye, below 0 for a ceiling; None for one that is only painted.
        self.below = None
        #: Whether its places are those of a picture, seen by its painter's eye.
        self.is_painted = below is None and above is None or horizon is not None
        if below is not None or above is not None:
            if painted or below is not None and above is not None:
                raise ValueError(f"P.Ground: {painted[0] if painted else 'above='} and {'below=' if below is not None else 'above='} don't go together. "
                                 "A ground is painted, and seen by its painter's eye, `P.Ground(-2.6, horizon=.9)`, or lies in the world, seen by the scene's camera, "
                                 "`P.Ground(below=1.6)`, `P.Ground(above=3)` for a ceiling")
            self.below = float(below if below is not None else -above)
            if not (below if below is not None else above) > 0:
                raise ValueError("P.Ground: below= and above= are how far from the camera's eye it is, more than 0")
            if horizon is not None:  # as one whose feet are so far under the horizon, in a picture that is as far as a unit there is one of the world
                self._space = _painter(horizon, eye, -self.below)
            # So far under the eye, in whichever ground's space it is asked for: another level of the same picture has other feet.
            super().__init__(self, lambda space: space.through(space.up, space.eye.stands - space.up * self.below), True)
            return
        if y is None or (horizon is None) == (tilt is None):
            raise ValueError("a ground is painted towards a horizon, `P.Ground(-2.5, horizon=1)`, or from above, `P.Ground(-2.5, tilt=30*P.DEGREES)`, or lies in "
                             "the world, `P.Ground(below=1.6)`: say one of the three")
        foot = np.array([0.0, float(y), 0.0])
        if tilt is not None:
            if eye is not None:
                raise ValueError("a ground seen from above at an angle, tilt=, is seen from infinitely far: leave eye= out")
            if not 0 < tilt <= math.pi / 2:
                raise ValueError(f"a ground is seen from above, at an angle over 0 and up to 90 degrees, not {math.degrees(tilt):g}")
            self._space = Space(Eye(0.0, 0.0, 0.0), np.array([0, math.cos(tilt), math.sin(tilt)]), np.array([0, -math.sin(tilt), math.cos(tilt)]), foot)
        else:
            high = tuple(horizon)[1] if isinstance(horizon, (tuple, list, np.ndarray)) else horizon
            if not high > y:
                raise ValueError(f"the eye looks from above the ground: its horizon is drawn above {y:g}, not at {high:g}")
            self._space = _painter(horizon, eye, float(y) - float(high))
        super().__init__(self, Space.ground, True)

    def space(self, scene=None) -> Space:
        """Who sees it, and how it lies there. One in the world is seen by the camera of `scene`, as that first stands:
        this is asked in the compile, for how a camera looks that nobody has told is settled there."""
        if self.below is not None and scene is not None:
            from palladion.mobject.planes import space_of

            return space_of(self, scene)
        if self.below is not None:
            if self.is_painted:
                return self._space
            raise NotImplementedError("P.Ground(below=...) lies in the world, before the scene's camera, and has no place in a flat picture: what lies there is "
                                      "laid there, `floor.lay_flat(below=1.6)`, and then lit. `P.Ground(-2.6, horizon=.9)` is a ground as it is painted")
        return self._space

    @property
    def eye(self) -> Eye:
        return self.space().eye

    @property
    def up(self) -> np.ndarray:
        return self.space().up

    @property
    def front(self) -> np.ndarray:
        return self.space().front

    def wall(self, foot, turn: float = 0.0, to=None) -> Surface:
        """The wall whose foot is drawn at the height `foot`, or through the place `foot` there, turned about the upright from one that
        faces us: at 90 degrees it goes straight away from us. `to=`, a second place, is another where it is drawn to stand on the ground, in place of a
        turn. What is laid on that, `poster.lay_on(wall)`, counts from `foot` along it and up."""
        self._places("wall")
        if to is not None:
            if turn:
                raise ValueError("wall(...): to= says which way it goes, and so does turn=: say one of the two")
            a, b = (Placed(self, tuple(map(float, place(p)))) for p in (foot, to))
            if np.hypot(*np.subtract(a.at, b.at)) < 1e-6:
                raise ValueError(f"wall({a.at}, to={b.at}): two places of its foot, one apart from the other")

            def ways(space: Space) -> tuple:
                try:
                    p, q = a.of(space), b.of(space)
                except ValueError as e:
                    raise ValueError(f"a wall stands on the ground, and its foot is drawn short of the horizon at {space.eye.y:g}: {e}") from None
                return p, unit(q - p), space.up

            wall = self._by(ways, f"ground.wall({_said(a.at)}, to={_said(b.at)})")
            wall.is_wall = True
            return wall
        given = tuple(map(float, place(foot))) if isinstance(foot, (tuple, list, np.ndarray, Mobject)) else (None, float(foot))

        def plane_in(space: Space) -> Plane:
            x, y = given
            if space.eye.k and not (y < space.eye.y if self.below is None or self.below > 0 else y > space.eye.y):
                raise ValueError(f"a wall stands on the ground, and its foot is drawn below the horizon at {space.eye.y:g}, not at {y:g}")
            at = self.plane_in(space).drawn(space.eye, space.eye.x if x is None else x, y)
            return space.through(math.cos(turn) * space.front + math.sin(turn) * np.array([1.0, 0, 0]), at)

        def ways(space: Space) -> tuple:
            x, y = given
            at = self.plane_in(space).drawn(space.eye, space.eye.x if x is None else x, y)
            return np.array(at, float), math.cos(turn) * np.array([1.0, 0, 0]) - math.sin(turn) * space.front, space.up

        wall = Surface(self, plane_in, False, ways, f"ground.wall({_said(foot)}{f', turn={turn:g}' if turn else ''})")
        wall.is_wall = True
        return wall

    def backdrop(self, distance: float = 1000.0) -> Surface:
        """An upright plane that faces the painter `distance` units away: `hills.at_distance(on=ground.backdrop(80))`. Without a number it is so far that no
        travel moves it, for sky. It stands where it is as the camera turns, as a drawing that is only given a distance doesn't."""
        self._places("backdrop")
        if not distance > 0:
            raise ValueError(f"backdrop({distance:g}): how far away it is, more than 0")

        def ways(space: Space) -> tuple:
            return space.eye.stands - space.front * distance, unit(np.cross(space.up, space.front)), space.up

        wall = self._by(ways, f"ground.backdrop({distance:g})")
        wall.is_wall = True
        return wall

    def level(self, height: float | None = None, *, at=None, on: Surface | None = None) -> Surface:
        """What is level so high over the ground, a table or a stair; a ceiling. Or `at=` a place of the picture, on the surface `on` that is seen there:
        `ground.level(at=(-4, 3), on=left_wall)`."""
        if (height is None) == (at is None):
            raise TypeError("level(1.1) is so high over the ground, level(at=(x, y), on=wall) as high as what is drawn there on a wall: say one of the two")
        if at is not None:
            self._places("level(at=...)")
            by = at if isinstance(at, Placed) else self._placed(on, at, "level(at=..., on=wall)")
            return Surface(self, lambda space: space.through(space.up, by.of(space)), True,
                           lambda space: (space.up * float(space.up @ by.of(space)) + _under_eye(space), *_across(space)), f"ground.level(at={_said(by.at)}, on={by.on!r})")
        if self.below is not None:
            down = self.below - height
            if down == 0:
                raise ValueError("this is as high as the camera's eye, and seen from its edge")
            seen = {} if not self.is_painted else dict(horizon=(self._space.eye.x, self._space.eye.y), eye=1 / self._space.eye.k)
            return Ground(below=down, **seen) if down > 0 else Ground(above=-down, **seen)
        return Surface(self, lambda space: space.through(space.up, space.foot + space.up * height), True)

    def through(self, p, q, r) -> Surface:
        """The plane through three places: of the ground, where they are drawn, `(x, y)`, or of another surface, `wall.place(x, y)`. A roof by its eave and its
        ridge, a ramp, a stair, a hillside. A plan laid on it counts from `p`, its x towards `q` and its y to the left of that as we see it."""
        self._places("through")
        by = [v if isinstance(v, Placed) else self._placed(self, v, "through(...)") for v in (p, q, r)]

        def ways(space: Space) -> tuple:
            a, b, c = (v.of(space) for v in by)
            for one, other, (i, j) in ((a, b, "pq"), (b, c, "qr"), (a, c, "pr")):
                if np.linalg.norm(one - other) < 1e-9 * np.linalg.norm(space.eye.stands - one):
                    raise ValueError(f"through(p, q, r): {i} and {j} are one place, and a plane goes through three")
            if np.linalg.norm(np.cross(b - a, c - a)) < 1e-6 * np.linalg.norm(b - a) * np.linalg.norm(c - a):
                raise ValueError("through(p, q, r): the three lie on one line, and many planes go through that")
            along = unit(b - a)
            return a, along, unit(c - a - along * float(along @ (c - a)))

        out = self._by(ways, f"ground.through({', '.join(_said(v.at) for v in by)})")
        out.keeps_x = True
        return out

    def _by(self, ways, said: str) -> Surface:
        return Surface(self, lambda space: space.through(np.cross(*ways(space)[1:]), ways(space)[0]), False, ways, said)

    def _placed(self, on, at, word: str) -> Placed:
        if not isinstance(on, Surface):
            raise TypeError(f"{word}: on= is the surface that is seen there, `ground.wall(...)`, not {on!r}")
        return Placed(on, tuple(map(float, place(at))))

    def _places(self, word: str) -> None:
        if not self.is_painted:
            raise NotImplementedError(f"ground.{word}: `P.Ground(below={self.below:g})` is no picture, by whose places a wall is found. If it is painted, say where its horizon is, "
                                      f"`P.Ground(below={self.below:g}, horizon=.9)`; else a wall is a drawing that stands there, `wall.stand_on(ground, at=(-3, 4)).rotate("
                                      "90*P.DEGREES, axis=P.UP)`")

    def point_at(self, place) -> np.ndarray:
        """Where a place of a ground in the world is seen in the frame, at each moment, for a label, an arrow or the camera's focus:
        `ground.point_at((3, 12))`, 3 to the right of where the camera first stands and 12 ahead."""
        from palladion.mobject.planes import level, point_at

        return point_at(level(self, "point_at(...)"), place)

    def under(self, foot) -> Under:
        """`front=` of a lamp that hangs or stands straight above a place of the ground, which is a place of the picture or an object."""
        drawn, (_, up, over) = place(foot, live=True), self.space().up
        if up < 1e-6:
            raise ValueError("a ground seen straight from above doesn't show how high a thing over it is: say how far before the picture it is, `front=3`")
        return Under(self, drawn, self.drawn(*drawn)[2], float(over / up), foot)


def stand(h: Mobject, on: Surface, at=None, foot=None) -> Mobject:
    """Has a drawing stand on a ground that is painted, or on a level of it: where it is drawn, which nothing moves."""
    from palladion.rig.reads import as_it_begins

    if not isinstance(on, Surface):
        raise TypeError(f"stand_on({on!r}): a drawing stands on a `P.Ground(...)`, or on what is level over it, `ground.level(1.1)`")
    if on.ground.below is not None:
        raise NotImplementedError("stand_on: a ground in the world, `P.Ground(below=...)`, is one for drawings that have a distance, and those don't stand yet")
    if not on.is_level:
        raise ValueError("stand_on: nobody stands on a wall: name the ground, or `ground.level(h)`")
    if at is not None:
        raise ValueError("stand_on(at=...): a painted ground has no plan to count in, and who stands on it stands where they are drawn. Move them there, and "
                         "say what of them touches the ground, `foot=shoe`")
    several = isinstance(foot, (tuple, list)) and any(isinstance(v, (Mobject, tuple, list, np.ndarray)) for v in foot)
    foot = () if foot is None else tuple(foot) if several else (foot,)
    if len(foot) > 2:
        raise ValueError("stand_on(foot=...): what touches the ground is a place or an object of the drawing, or two")
    drawing = tuple(m for m in h.get_family() if m.node is not None)
    if not drawing:
        raise ValueError(f"stand_on: {h!r} holds nothing that is drawn")
    record = Stand(on, foot, tuple(tuple(as_it_begins(v) if is_expr(v) else float(v) for v in place(f)) for f in foot), drawing)
    for m in drawing:
        m.node.__dict__["stood"] = record
    return h
