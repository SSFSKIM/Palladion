"""`P.Lamp`, one lamp for drawings and for solids. What it is follows from its words: one at a place lights the drawings it is
given to, a panel has a `size`, a small ball a `radius` or an `angle`, one with a `direction` is far away, one with a `picture` is what
is drawn there and shines, and one with a `sky` is light from all round.

Its handle is a dot that nobody sees: a dot is moved, coloured, faded, grouped and copied as every object is, and its numbers
are trackers. What the package has of it is made of that as the scene is written:

- **On drawings** a FormLamp (`light/__init__.py`), where the dot is in the picture, and what gives its light a shape there (`through.py`). A
  picture and a sky have none: they give wide light (`given.py`).
- **On solids** (`stand`, once every clip is written) a light of the package under the scene's root, which reads where the dot
  stands, what it is aimed at and how far it has faded. Its power is measured once, as the lamp comes on, against `ONE` lux on
  what it is aimed at.
- **In a scene of both** the FormLamp stands where the camera sees the lamp.

A panel and a ball are held by their dots' nodes, since a path's points have no depth in the package."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.core import Camera, FormLamp, Light, Shader, ShaderValue, Tracker, default_light, lighting
from palladion.core import nodes as N
from palladion.core.scene import SceneInvalid
from palladion.core.tables import Copies
from palladion.expr import Expr
from palladion.geometry.arc import Dot
from palladion.ground import Surface, Under, place_in_copy
from palladion.mobject import stepping as _stepping
from palladion.mobject.at_line import FilmHolds
from palladion.mobject.collection import Group
from palladion.mobject.effects import _number, _one_color
from palladion.mobject.frame import add, direction_turn, inverse, linear_of, matmul3, mul
from palladion.mobject.handle import Mobject, _guard_edit, is_view
from palladion.mobject.stepping import CALL
from palladion.mobject.style import is_solid
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import Vector, as_point, fold, is_expr, point
from palladion.theme.colors import linear_to_srgb, srgb_to_linear

from . import form as F
from .through import screens

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

_KEY = default_light.SETS[default_light.DEFAULT].lamps[0]  # the main lamp of a scene that states none
ONE, WHITE = _KEY.lux, linear_to_srgb(_KEY.color)  # `strength=1` gives as many lux to what a lamp is aimed at; its colour unless said
_MADE = [False]  # whether a lamp was ever made here that solids know
_PLACING = ("translation", "rotation", "angle", "scale", "skew")

#: How much wider the edge of a shadow on a ground is for each unit it has come, a Gaussian's width.
SPREADS = .04
#: The same in the world, where a shadow falls on a wall many times as far off as a painter puts one: at .04 a man three metres before it was a cloud there.
SPREADS_THERE = .015

_UNTURNED = {"rotation": (0.0, 0.0, 0.0, 1.0), "angle": 0.0}

PANEL = "`P.Lamp((-3, -4, 5), size=(2, 1), aim=clock)`"
BALL = "`P.Lamp(candle, radius=.03)`"
CONE = "`P.Lamp((0, 0, 4), angle=30 * P.DEGREES, aim=stage)`"
SMALL, RIM = .05, .2  # the radius of one with an angle= alone, and how much of a cone its soft rim is
NEAREST = .5  # of what the camera first sees, from the middle to the rim: a ball without an aim, amid it all, is measured no nearer than that
_ROUND = 2 * math.pi  # the angle of a ball that shines to all sides
FAR = "`P.Lamp(direction=(-.8, -.5, .6))`"
_SHAPED = ("gives a shape to a lamp's light on drawings, and a panel's has none yet: one without a size= takes it, "
           "`P.Lamp((2, 3), front=1.5, through=panes)`")
_NO_UNITS = f"a lamp at a place alone lights drawings, which know no units: strength= says how strong it is. For solids, {BALL} or {PANEL}"
_MADE_SO = f"a lamp is what it was made as: say %s= where it is made, {BALL}, {CONE}"
_PICTURE, _SKY = "`P.Lamp(picture=screen)`", "`P.Lamp(sky=(\"#c9d6e6\", \"#8f9aa6\"))`"
_WIDE_ALONE = "lights drawings, which know no units: strength= says how strong it is"
_OF_SOLIDS = ("specular", "diffuse", "only", "exclude")
# Why a word is not of a lamp, by what the lamp is: at a place ("near"), far away ("far"), a panel, a small ball, what is drawn somewhere, a sky.
_NOT_OF = {
    "far": {
        "aim": "a lamp far away shines from its `direction` everywhere. One that shines at a thing stands at a place and has a "
               f"size=: {PANEL}",
        "size": "a lamp far away has no size: angular_size= says how wide it looks, in radians. A panel stands at a place: "
                f"{PANEL}",
        "front": "front= is of a lamp at a place, how far that is before the picture; the third number of a direction says it of one far away",
        "reach": "reach= is of a lamp at a place: one far away is as strong everywhere",
        "radius": "a lamp far away has no size: angular_size= says how wide it looks, in radians. A small ball of light stands at a place: "
                  f"{BALL}",
        "angle": f"a lamp far away lights everything from one side. One whose light is held to a cone stands at a place: {CONE}",
        "stands_in": "a lamp far away stands in nothing: stands_in= is of a small ball of light, whose shade or bulb it names",
        "power": "a lamp far away has no power of its own: illuminance= says what it gives a surface that faces it, in lux"},
    "panel": {
        "direction": "a panel shines at what it is aimed at: aim=, or `lamp.aim_at(point)`",
        "front": "how far a panel is before the picture, the third number of its place says",
        "reach": "a panel's light weakens with the distance by itself: reach= is of a lamp for drawings alone",
        "angular_size": "how wide a panel is its size= says, in units of the scene; angular_size= is of a lamp far away",
        "radius": f"a panel has its size=, (width, height). A lamp with a radius= is a small ball of light: {BALL}",
        "angle": f"a panel shines to all of one side. One whose light is held to a cone is a small ball, without a size=: {CONE}",
        "stands_in": "stands_in= is of a small ball of light, whose shade or bulb it names: a panel's edge stands before what holds it",
        "through": f"through= {_SHAPED}", "behind": f"behind= {_SHAPED}", "away": f"away= is of what {_SHAPED}",
        "soft": "how soft a panel's shadows are its size= says: the larger, the softer. soft= is of a lamp for drawings"},
    "ball": {
        "direction": f"a small ball of light stands at a place, and its cone shines at what it is aimed at: aim=, or "
                     f"`lamp.aim_at(point)`. One far away is {FAR}",
        "size": f"a lamp with a radius= or an angle= is a small ball, {BALL}. One with a size= is a panel, {PANEL}, which has no angle: say one of them",
        "front": "how far a small ball of light is before the picture, the third number of its place says",
        "reach": "a small ball's light weakens with the distance by itself: reach= is of a lamp for drawings alone",
        "angular_size": "how large a small ball of light is its radius= says, in units of the scene; angular_size= is of a lamp far away",
        "through": f"through= {_SHAPED}", "behind": f"behind= {_SHAPED}", "away": f"away= is of what {_SHAPED}"},
    "near": {
        "direction": f"a lamp is what it was made as: one far away is {FAR}",
        "aim": f"a lamp that shines at a thing has a size= or an angle=: {PANEL}, {CONE}",
        "size": f"a lamp is what it was made as: say size= where it is made, {PANEL}",
        "radius": _MADE_SO % "radius", "angle": _MADE_SO % "angle", "stands_in": f"stands_in= is of a small ball of light for solids, {BALL}",
        "angular_size": f"angular_size= is of a lamp far away, {FAR[:-2]}, angular_size=.05)`",
        "power": _NO_UNITS, "illuminance": _NO_UNITS,
        "casts_shadows": f"a lamp at a place alone lights drawings, which cast none. For solids, {BALL} or {PANEL}",
        **dict.fromkeys(_OF_SOLIDS, f"a lamp at a place alone lights the drawings it is given to, "
                        f"`fox.set_light(lamp)`, and this is said of one for solids, {BALL} or {PANEL}")},
    "picture": {
        "direction": "what is drawn shines to all sides from where it stands: front= says how far before the picture, away=ground.wall(...) in what",
        "radius": "a lamp that is a picture is as large as that is drawn", "angle": "what is drawn shines alike to all sides, and is held to no cone",
        "stands_in": f"stands_in= is of a small ball of light for solids, {BALL}",
        "size": "a lamp that is a picture is as large as that is drawn. A panel that shows a picture to solids is not built yet; for drawings leave size= out",
        "aim": "what is drawn shines alike to all sides, and at nothing in particular",
        "color": "a lamp that is a picture has the picture's colours: change those, and strength= says how much it shines",
        "reach": "how far the light of a picture goes follows from how large it is drawn: strength= makes it stronger",
        "angular_size": "a lamp that is a picture is as large as that is drawn",
        "power": f"a lamp that is a picture {_WIDE_ALONE}", "illuminance": f"a lamp that is a picture {_WIDE_ALONE}",
        "through": "through= is of a lamp at a place or far away: what stands before a picture that shines is named by casts=",
        "behind": "behind= is of a lamp at a place or far away: what stands before a picture that shines is named by casts=",
        "soft": "the light of a picture has no border: how soft it is follows from how large it is drawn",
        "casts_shadows": "a lamp that is a picture lights drawings: `set_light(casts=...)` names what stands in its way",
        **dict.fromkeys(_OF_SOLIDS, f"a lamp that is a picture lights the drawings it is given to, `fox.set_light(lamp)`, and this is said of one for solids, {PANEL}")},
    "sky": {
        "direction": "a sky's light comes from all round: name ways in it, `P.Lamp(sky=[(P.UP, \"#5a78b8\"), (P.LEFT, \"#ff9a5a\")])`",
        "radius": "a sky has no size: it is all round", "angle": "a sky's light comes from all round, and is held to no cone",
        "stands_in": f"stands_in= is of a small ball of light for solids, {BALL}",
        "size": "a sky has no size: it is all round", "aim": "a sky's light comes from all round, and is aimed at nothing",
        "color": f"a sky's colours are said by sky=, {_SKY}",
        "front": "a sky is all round and stands nowhere", "away": "a sky is all round and stands nowhere",
        "reach": "a sky's light is as strong everywhere", "angular_size": "a sky has no size: it is all round",
        "power": f"a sky {_WIDE_ALONE}", "illuminance": f"a sky {_WIDE_ALONE}",
        "through": "through= is of a lamp at a place or far away: draw what the sky is seen through, and name what stands in its way by casts=",
        "behind": "behind= is of a lamp at a place or far away: name what stands in a sky's way by casts=",
        "soft": "a sky's light has no border",
        "casts_shadows": "a sky lights drawings: `set_light(casts=...)` names what stands in its way",
        **dict.fromkeys(_OF_SOLIDS, f"a sky lights the drawings it is given to, `fox.set_light(lamp)`, and this is said of one for solids, {PANEL}")},
}
for _kind, _others in (("near", ("picture", "sky")), ("far", ("picture", "sky")), ("panel", ("picture", "sky")), ("ball", ("picture", "sky")), ("picture", ("sky",)), ("sky", ("picture",))):
    for _other in _others:
        _NOT_OF[_kind][_other] = f"a lamp is what it was made as: {({'picture': 'one that is a picture is ' + _PICTURE, 'sky': 'a sky is ' + _SKY})[_other]}"
    if _kind != "picture":
        _NOT_OF[_kind]["gap"] = "gap= is of what is drawn and shines, how far it stands before its wall: `P.Lamp(picture=sign, away=ground.wall(-1.1), gap=.15)`"
_GAP = "how far a picture that shines stands before its wall"
ONE_PLACE = ("where a picture that shines stands is said once: how far before the drawing by front=, in what by away=ground.wall(...), or on what "
             "by `lamp.stand_on(ground)`, as by `screen.stand_on(ground)`")
DRAWN_ALONE = f"a lamp is a picture of what is drawn, {_PICTURE}, and not of a solid. What gives light to solids is {PANEL}"
_UNITS = ("power", "illuminance")
_SHARES = ("diffuse", "specular")  # numbers that multiply a part of its light on solids
_THINGS = ("only", "exclude")
_CONSTANT = ("angular_size", "casts_shadows", "stands_in", *_THINGS)
_PLACED = ("panel", "ball")  # what stands at a place in the world and shines at a point of it
_AT = "what it is placed at"  # `stands_in` where nobody said it


def _word(name: str, doc: str) -> property:
    return property(lambda self: self._read_word(name), lambda self, value: self._write_word(name, value), doc=doc)


class Lamp(Dot):
    """A lamp, for solids and for drawings. What it is follows from what is said of it:

    - `P.Lamp((-3, -4, 5), size=(2, 1), aim=clock)` is a panel, evenly bright, that shines at the clock, wherever either goes;
      without an `aim`, at the middle of what the camera first sees. The larger it is, the softer its shadows and highlights.
    - `P.Lamp(candle, radius=.03)` is a small ball of light that shines to all sides: a flame, a bulb, a lantern. The larger it is, the
      softer its shadows and the wider its glints. Placed at an object it stands in that: the bulb round it throws no shadow of its
      light. `stands_in=lantern` says so of a shade or a housing, `stands_in=None` of nothing.
    - `P.Lamp((0, 0, 4), radius=.05, angle=30 * P.DEGREES, aim=stage)` holds that light to a cone, so wide from rim to rim: a spot, a
      headlight, a torch. `soft`, from 0 to 1, is the share of the cone over which it falls off to its rim, .2 unless stated. Without
      a `radius` it is .05 large.
    - `P.Lamp(direction=(-.8, -.5, .6))` is far away on that side, as the sun is; `angular_size` is how wide it looks, in
      radians, .53 degrees unless stated; `angular_size=(17 * P.DEGREES, 25 * P.DEGREES)` is a window far away, as wide and high,
      whose shape is seen in what is polished.
    - `P.Lamp(candle, front=1.5)` lights drawings alone, `front` before the picture; at `reach` from it its light is half as
      strong (None: as strong everywhere).

    On drawings its light may have a shape. `through=panes`: it lights only where the panes are, as through a window, and
    `behind=leaves`: only where they aren't. Either is drawn where that light or shade is to fall on the picture as the film begins,
    isn't seen itself, and moves and turns as any object does; the lamp's own moves carry the light over what it falls on. It stands
    `away` before the picture: half of the way to a near lamp, and for a far one as far as it is wide. `soft` is how wide its edge
    is, in how thick its shapes are, and wider on what lies farther from it; 0 is a hard edge, as sharp as a drawn shape's.

    In a drawing that has a `P.Ground`, `front=ground.under(foot)` is how far away a lamp is that stands or hangs over that place,
    what it shines through is drawn where its light falls on the floor or the wall that is there, `away=ground.wall(-1)` has that
    stand in the wall, a window that is in the picture, and `soft` of a lamp without one is how much wider the edges of shadows get
    for each unit they come.

    Among drawings that stand in the world it is where it burns: at a bulb that stands there, `P.Lamp(post["bulb"])`, or by
    `lamp.stand_on(ground, at=(3, 12), above=2.4)` and `lamp.at_distance(12)`, `front` 0 unless said. It then lights the front of who is
    behind it and the back of who is before it, and what `casts=` names throws its shadow over the floor and the walls that are there.

    `scene.add(lamp)` lights the solids, in the place of the lamps a scene has by itself; `fox.set_light(lamp)` lights a
    drawing. In a scene of both, a lamp that is added as well lights the drawing from where the camera sees it; one that is not
    stands in the picture, x to the right and y up. It is seen by what it lights alone: draw the flame yourself.

    `strength` is how strongly it burns: 1 as it was made, 0 off. As it is made it lights what it is aimed at, or else the middle
    of what the camera first sees, as a well exposed picture wants. That is measured once, as the lamp comes on, each lamp by
    itself, and is a power from then on: a lamp that moves away lights less, and a panel that grows lights about the same, more
    softly. A cone made narrower is as bright within. The `aim` of a ball that shines to all sides says where that is measured. `power=`
    in lumens (a panel, or a ball with all that its cone holds back) or `illuminance=` in lux says in units how it is made, and
    `strength` goes on top.

    `P.Lamp(picture=screen)` is what is drawn there: a television, a neon sign, a fire, a lit window shines on the drawings it is given to by
    its colours, its size and its place, as they are at each moment, and many times brighter than it is drawn, as what glows is: with
    `strength=1` as a screen in a dark room. It stands `front` before the picture, 0 unless you say, on the ground it is said to `stand_on`,
    or at a wall, `away=ground.wall(-1.1)`. There it hangs a little before the wall and lights that round itself, a thin neon tube close to it and a
    television at most .1 of a unit; `gap` says how far, and `gap=0` is in the wall, which stays dark. It is the drawing itself and no copy: move and fade
    that, and add it to the scene; what is never on the scene shines unseen.

    `P.Lamp(sky=("#c9d6e6", "#8f9aa6"))` is light from all round, from above and from the horizon, as far as nothing stands in its way; one colour
    for both, or by ways, `sky=[(P.UP, "#5a78b8"), (P.LEFT, "#ff9a5a")]`, mixed between. Even one way takes a list,
    `sky=[(P.UP, "#5a78b8")]`: a bare pair is two colours, since a direction can also be an RGB triple.

    What it lights casts shadows, the softer the larger the lamp is; `casts_shadows=False` leaves them out, for the whole film. In
    them is what the lit things throw back, and under lamps far away alone a little daylight too: under a panel alone they are deep, and
    want a second lamp or a sky. `P.Scene(fill_light=2)` is twice as much of both, 0 none.

    `specular=` and `diffuse=` multiply, each by itself, what glints of its light and what of it lights matte things: with
    `diffuse=0` it only sets glints, as an eye light does, and with `specular=0` it fills without a spot on what is polished.
    Up to 64 lamps may burn at once, and what one costs goes by how much of the picture its light shows in: at 1920 x 1080 on an L4
    the shadows of a street under its lamps take some 8 ms a frame, those of a hall whose 60 lamps overlap everywhere some 40. One at
    strength 0 costs nothing. A Mac takes eight.

    `only=[her, chair]` lights those and all that is in them, `exclude=floor` everything but it; its shadows on them are then thrown by
    those that it lights. Solids alone are lit so.

    It is moved, coloured, faded, grouped and copied as a dot is, and its light goes with it. Every number is its own:
    `lamp.strength = 2`, `lamp.set(size=(3, 1))`, `lamp.animate.set(strength=0)`, `lamp.set(strength=1 + .1 * X.sin(9 * P.time()))`;
    `lamp.strength` itself is a tracker, and `sun.direction.animate.set_value((.3, .5, .7))` has a sun go there on the shortest way
    round, where `sun.animate.set(direction=...)` goes straight. Its `direction` and `size` are those it lights with, however it was turned and sized
    before; so with a ball's `radius`. What draws it with a place of its own, a `P.Layer` or a figure, turns and sizes that further."""

    def __init__(self, at=None, *, direction=None, picture=None, sky=None, size=None, radius=None, angle=None, aim=None, color=None, strength=None,
                 power=None, illuminance=None, front=None, reach=None, through=None, behind=None, away=None, gap=None, soft=None, angular_size=None,
                 casts_shadows=None, stands_in=_AT, specular=None, diffuse=None, only=None, exclude=None, key: str | None = None):
        said = {name: v for name, v in (("direction", direction), ("picture", picture), ("sky", sky), ("size", size), ("radius", radius),
                                        ("angle", angle), ("aim", aim), ("strength", strength), ("power", power),
                                        ("illuminance", illuminance), ("front", front), ("reach", reach), ("through", through),
                                        ("behind", behind), ("away", away), ("gap", gap), ("soft", soft), ("angular_size", angular_size),
                                        ("casts_shadows", casts_shadows), ("specular", specular),
                                        ("diffuse", diffuse), ("only", only), ("exclude", exclude)) if v is not None}
        if stands_in is not _AT:
            said["stands_in"] = stands_in
        if at is None and direction is None and picture is None and sky is None:
            if size is not None:
                raise ValueError(f"a panel stands at a place: {PANEL}")
            if radius is not None or angle is not None:
                raise ValueError(f"a small ball of light stands at a place: {BALL}, {CONE}")
        if sum(v is not None for v in (at, direction, picture, sky)) != 1:
            raise ValueError("a lamp is at a place, `P.Lamp(candle, front=1.5)`, or shines from a direction, "
                             f"`P.Lamp(direction=(-.8, .5, .3))`, is what is drawn somewhere, {_PICTURE}, or a sky, {_SKY}: say one of the four")
        kind = "picture" if picture is not None else "sky" if sky is not None else "far" if at is None else (
            "ball" if radius is not None or angle is not None else "near" if size is None else "panel")
        if color is not None and "color" in _NOT_OF[kind]:
            raise ValueError(_NOT_OF[kind]["color"])
        for word in said:
            if word != kind and (why := _NOT_OF[kind].get(word)) is not None:
                raise ValueError(why)
        if kind == "ball" and soft is not None and angle is None:
            raise ValueError("soft= of a small ball of light is how much of its cone its soft rim is: say angle= too. The ball's radius= says how "
                             "soft its shadows are")
        self._check_units(said)
        wide = kind in ("picture", "sky")
        shapes, soft_ = ((), None) if wide else screens(through, behind, away, None if kind == "ball" else soft)
        follows, flat = isinstance(at, Mobject), kind == "near"
        shows = _shown(picture, away, front) if kind == "picture" else None
        # A dot nobody sees, whose stroke of no width has an opacity all the same: `set_opacity` and `fade` say it.
        super().__init__(shows.middle() if shows is not None else (0, 0, 0) if not flat else at.get_center() if follows else (*tuple(at)[:2], 0), radius=1e-4, fill_opacity=0,
                         stroke_opacity=1, stroke_width=0, key=key,
                         color=color if color is not None else WHITE if kind in _PLACED else F.LAMP)
        self._kind, self.far = kind, kind == "far"
        self._plain = color is None  # whether nobody said its colour
        self._screens, self._soft, self.over = shapes, soft_, None  # what it shines through and past; the place under it (`Under`)
        if follows:
            self.always.move_to(at)
        elif kind in _PLACED:
            self.shift(as_point(at, "a lamp's place"))
        self._angular_size = self._casts_shadows = self._only = self._exclude = None
        self._stands_in = _AT
        if angular_size is not None:
            self._constant("angular_size", angular_size)
        if kind not in ("near", "picture", "sky"):
            self._constant("casts_shadows", casts_shadows)
            for word in ("stands_in", *_THINGS):
                if word in said:
                    self._constant(word, said[word])
        self._strength, self._unit = ValueTracker(_number("a lamp's strength", said.get("strength", 1.0))), None
        self._stands_at, self._shines_at = _Things(*([at] if follows else [])), _Things()
        lamp = self._lamp = None if wide else FormLamp(far=self.far)
        values = [self._strength]
        #: Whether its light is wide, from what is drawn or from all round (`given.py`), and no lamp's on a form.
        self.wide = wide
        if wide:
            if kind == "picture":
                self._front = Front(0.0)
                self._hang(0.0 if front is None else front)
                values.append(self._front)
                if gap is not None:
                    self._gap = ValueTracker(_number(_GAP, gap))
                    values.append(self._gap)
                self.node.shows = shows
            else:
                self._sky_ways, self._sky_colors, self._sky_form = _sky_of(sky)
                values += [t for some in (self._sky_ways, self._sky_colors) for them in some for t in them]
            self.node.add(*(v.node for v in values))
            self.node._palladion_lamp = self
            _MADE[0] = True
            return
        if kind != "near":
            self._diffuse, self._specular = (ValueTracker(_number(f"a lamp's {word}", said.get(word, 1.0))) for word in _SHARES)
            values += [self._diffuse, self._specular]
        if kind == "near":
            self._front, self._front_said = Front(0.0), front is not None
            self._hang(1.5 if front is None else front)
            self._reach = ValueTracker(0.0 if reach is None else _number("a lamp's reach", reach))
            lamp.translation, lamp.reach = (0.0, 0.0, self._front.value), self._reach.value
            values += [self._front, self._reach]
        elif kind == "far":
            self._toward = tuple(of(v) for of, v in zip((_Toward, ValueTracker, ValueTracker), self._taken("direction", direction)))
            self._upright = 1  # which axis is up where it shines, `_goes_round`: the picture's, or the world's (`place`)
            lamp.translation = _unit([t.base for t in self._toward])
            values += self._toward
        else:
            if kind == "panel":
                self._sides = tuple(ValueTracker(v) for v in self._taken("size", size))
                values += self._sides
            else:
                self._radius, self._angle, soft_ = (ValueTracker(self._taken(word, v)[0]) for word, v in (
                    ("radius", SMALL if radius is None else radius), ("angle", _ROUND if angle is None else angle), ("soft", RIM if soft is None else soft)))
                values += [self._radius, self._angle]
                self._soft = soft_
            self._aim, self._aimed = tuple(ValueTracker() for _ in range(3)), aim is not None
            if aim is not None:
                for tracker, v in zip(self._aim, self._taken("aim", aim), strict=True):
                    tracker.set_value(v)
            values += self._aim
        if soft_ is not None:
            values.append(soft_)
        lamp.gain = self._shown(self._strength.value)
        self.node.add(lamp, *(v.node for v in values))
        for unit in _UNITS:
            if unit in said:
                self._made_in(unit, *self._taken(unit, said[unit]))
        self.node._palladion_lamp = self
        self.node.in_space = kind in _PLACED
        _MADE[0] = True

    @staticmethod
    def _check_units(said) -> None:
        if len(two := [u for u in _UNITS if u in said]) > 1:
            raise ValueError(f"{' and '.join(f'{u}=' for u in two)} each say how strong a lamp is made: say one of them. How strongly it "
                             "burns, strength= says beside either")

    def _shown(self, much):
        """`much` light, as far as it shows and has not faded."""
        return much * self.node.read("opacity") * self.node.read("visible") * self.node.read("stroke_opacity")

    def _made_in(self, unit: str, much) -> None:
        """Has it made so strong in lumens or in lux, of which its strength is a share."""
        if self._unit is None:
            self._much = ValueTracker(much)
            self.node.add(self._much.node)
        else:
            self._much.set_value(much)
        self._unit = unit

    # -- its words ---------------------------------------------------------------------------------------------------------
    strength = _word("strength", "How strongly it burns, a tracker: 1 as it was made, in units or, without any, for a well exposed "
                                 "picture, a picture that shines as a screen does; 0 off.")
    power = _word("power", "A panel's or a small ball's light in lumens, a tracker, where it was said so; else None. A ball's is what it sends to all "
                           "sides, of which its cone shuts out the rest.")
    illuminance = _word("illuminance", "In lux what it gives a surface that faces it, a panel or a small ball at what it is aimed at: a tracker, "
                                       "where it was said so; else None.")
    front = _word("front", "How far a lamp for drawings is before the picture, a tracker.")
    gap = _word("gap", "How far before the wall at which it stands a picture shines, a tracker; None where nobody said it: by how wide its lines are.")
    reach = _word("reach", "How far from a lamp for drawings its light is half as strong, a tracker; 0: as strong everywhere.")
    direction = _word("direction", "Where the light of a lamp far away comes from, its own turn included: a point, and as a tracker is, "
                                   "`sun.direction.animate.set_value((.3, .5, .7))`, on the shortest way round.")
    soft = _word("soft", "How wide the edge is of what it shines through or past, in how thick that is drawn, and 0 as sharp as a drawn shape's in a "
                         "picture of any size; or how much wider the shadows of one without that get on a ground for each unit they come; of a cone the "
                         "share of it, 0 to 1, over which its light falls off to the rim: a tracker, or None where nobody said it.")
    through = _word("through", "What it shines through, or None: an object like any other, `lamp.through.animate.shift(...)`.")
    behind = _word("behind", "What it shines past, or None: an object like any other.")
    picture = _word("picture", "What is drawn that it is, or None: the object it was given, to be changed as any other.")
    sky = _word("sky", "The colours of a sky, in the form they were given: one, one above and one at the horizon, or ways with their colours.")
    away = _word("away", "How far before the picture that stands, or the surface it or a lamp's own `picture` stands in, as it was made; None where nobody said it.")
    size = _word("size", "A panel's (width, height), its own size included.")
    radius = _word("radius", "How large a small ball of light is, its own size included.")
    angle = _word("angle", "How wide the cone is that a small ball's light is held to, in radians from rim to rim, a tracker: a whole turn where it shines "
                           "to all sides.")
    stands_in = _word("stands_in", "What a small ball of light stands in, over the whole film, whose surfaces throw no shadow of its light: the object "
                                   "it was placed at, unless it says another or None.")
    aim = _word("aim", "The point a panel or a cone shines at, or None where nobody said one. Set to a point, a value, or an object, which it "
                       "follows.")
    specular = _word("specular", "How much of its light glints on solids: 1 what there is, 0 none, a tracker.")
    diffuse = _word("diffuse", "How much of its light falls on the matte part of solids: 1 what there is, 0 none, a tracker.")
    only = _word("only", "The solids that it lights, over the whole film, all that is in them too; None: every one.")
    exclude = _word("exclude", "The solids that it doesn't light, over the whole film; None.")
    angular_size = _word("angular_size", "How wide a lamp far away looks, in radians, over the whole film; (wide, high) of a window.")
    casts_shadows = _word("casts_shadows", "Whether what it lights casts shadows, over the whole film: yes unless it says not to, or was put in place by "
                                           "`mirror_in`.")

    def _read_word(self, name: str):
        if "_kind" not in self.__dict__:  # of the dot that is its handle, as it is made
            return self.__dict__["_dots_" + name]
        if name == "stands_in":
            return self._holder()
        if name in _THINGS:
            return None if (held := self.__dict__["_" + name]) is None else held.them
        if name in _CONSTANT:
            v, what = self.__dict__["_" + name], vars(vars(self).get("_real", self))
            if v is None and name == "casts_shadows" and self._kind != "near":
                return "_mirrored" not in what
            return N.SUN_SIZE if v is None and self.far else v
        if name == "picture":
            return None if (shows := self.node.__dict__.get("shows")) is None else shows.handle
        if name in ("through", "behind"):
            return next((s._submobjects[0] for s in self._screens if s.word == name), None)
        if name == "away":
            shows = self.node.__dict__.get("shows")
            return next((s.away for s in self._screens), None if shows is None else shows.away)
        if name == "front" and self._kind == "picture" and self.node.shows.away is not None:
            raise ValueError(ONE_PLACE)
        if name == "direction" and not self.far:
            raise AttributeError("a lamp that is at a place has no direction: it shines to all sides, `lamp.animate.shift(...)` moves it"
                                 if self._kind == "near" else _NOT_OF[self._kind]["direction"])
        values = () if name == "aim" and not self.__dict__.get("_aimed") else self._values_of(name)
        if name in ("strength", *_UNITS, *_SHARES, "front", "gap", "reach", "soft", "angle"):
            return values[0] if values else None
        now = [t.value for t in values]
        if name == "sky":
            return _sky_said(self._sky_form, now) if now else None
        if name in ("direction", "size", "radius") and now:
            M, much = self._itself(live=True)
            now = [_over(c, much) for c in _through(M, now)] if name == "direction" else [mul(much, v) for v in now]
            if name == "radius":
                return now[0]
        if name == "direction" and not is_view(self) and isinstance(now := point(now), Vector):
            return _Direction(now, self)
        return point(now) if len(now) == 3 else tuple(now) or None

    def _itself(self, live: bool = False) -> tuple:
        """What its own node makes of the numbers of its direction and its size: the matrix of the node's turn and stretch, and how
        many times larger that draws it. As the film has them (`live`, and in a chain, with what that has done so far), else as the
        script has. Shrunk to nothing it keeps its direction."""
        node, chain = self.node, self._ops if is_view(self) else ()
        if not (live or is_view(self)) or _IN_CALL and CALL.get() is not None:
            M = linear_of(node)
            much = _larger(M)
            return (M, much) if is_expr(much) or much else (np.identity(3), 1.0)
        from palladion.mobject.lowering import _composed

        done = _composed(self)[0] if chain else np.identity(3)
        done = done if is_expr(k := _larger(done)) or k else np.identity(3)
        now = _Drawn(node, lambda n, prop: tuple(n.read(prop, k, captured=is_view(self) and self._vs.captured) for k in range(
            getattr(type(n), prop).components)))
        if self.far:
            size = now.current("scale")
            now.instead["scale"] = tuple(X.where(_dot(size, size) > 0, v, 1.0) for v in size)
        much = _larger(linear_of(_Drawn(now, **_UNTURNED)))  # a turn makes nothing larger
        if not self.far and _even(done):
            return None, mul(_larger(done), much)
        M = matmul3(done, linear_of(now))
        return M, mul(_larger(done), much) if _even(done) else _larger(M)

    def _values_of(self, name: str) -> tuple:
        """The trackers of a word: none where this lamp has no such word."""
        held = self.__dict__
        if name == "sky":
            values = tuple(t for some in (held.get("_sky_ways", ()), held.get("_sky_colors", ())) for them in some for t in them)
            return tuple(self._vs.view(vars(t).get("_real", t)) for t in values) if is_view(self) else values
        values = ((held["_much"],) if name == held["_unit"] else
                  (held["_" + name],) if held.get("_" + name) is not None and name in (
                      "strength", *_SHARES, "front", "gap", "reach", "soft", "radius", "angle") else
                  held.get({"direction": "_toward", "size": "_sides", "aim": "_aim"}.get(name), ()))
        return tuple(self._vs.view(vars(t).get("_real", t)) for t in values) if is_view(self) else values

    def _holder(self):
        """What a small ball of light stands in: what it says, or else the object it is placed at."""
        if self.__dict__["_kind"] != "ball":
            return None
        said = self.__dict__["_stands_in"]
        them = self.__dict__["_stands_at"].them if said is _AT else () if said is None else said.them
        return them[-1] if them else None

    def _write_word(self, name: str, value) -> None:
        if "_kind" not in self.__dict__:
            self.__dict__["_dots_" + name] = value
            return
        if (why := _NOT_OF[self._kind].get(name)) is not None:
            raise ValueError(why)
        if name in _CONSTANT:
            self._constant(name, value)
            return
        if name == "picture":
            raise NotImplementedError("what a lamp is a picture of is given where it is made, `P.Lamp(picture=...)`: that moves, changes and fades as any object does")
        if name == "away":
            raise NotImplementedError("in what a picture that shines stands is said where it is made, `P.Lamp(picture=screen, away=ground.wall(-1.1))`" if self._kind == "picture" else
                                      "how far before the picture what a lamp shines through stands is said where it is made, `P.Lamp((2, 3), through=..., away=1)`")
        if name == "front" and self._kind == "picture" and self.node.shows.away is not None:
            raise ValueError(ONE_PLACE)
        if name in ("through", "behind"):
            raise NotImplementedError(f"what a lamp shines {name} is given where it is made, `P.Lamp((2, 3), {name}=...)`: "
                                      f"`lamp.{name}` moves, grows and fades as any object does")
        whole = is_view(self) or _IN_CALL and CALL.get() is not None
        if name in _UNITS and name != self._unit:
            if whole:
                raise FilmHolds(f"this lamp was made {f'by {self._unit}=' if self._unit else 'without a unit'}, and the film holds that: "
                                f"say {name}= where it is made. How strongly it burns from here on, `lamp.set(strength=...)` says")
            _guard_edit(self)
            self._made_in(name, *self._taken(name, value))
            return
        if name == "aim" and value is None:
            if whole:
                raise FilmHolds("a panel without an aim shines at the middle of what the camera first sees, from the first frame on: aim "
                                "it at a point, `lamp.animate.aim_at((0, 0, 0))`")
            _guard_edit(self)
            self._aimed = False
            return
        if name in ("soft", "gap") and self.__dict__.get("_" + name) is None:
            if whole:
                raise FilmHolds("how soft the edges of this lamp's shadows are nobody has said, and the film holds that: say soft= where it is made" if name == "soft" else
                                "how far this picture stands before its wall nobody has said, and the film holds that: say gap= where the lamp is made")
            _guard_edit(self)
            setattr(self, "_" + name, tracker := ValueTracker(self._taken(name, value)[0]))
            self.node.add(tracker.node)
            return
        if name == "front" and isinstance(value, Under):
            if whole:
                raise FilmHolds("the place that a lamp hangs over holds for the whole film: say front=ground.under(...) where it is made")
            _guard_edit(self)
            self._hang(value)
            return
        trackers = self._values_of(name)
        if value is trackers[0]:  # `lamp.strength += 1`, which has changed it
            return
        values = self._taken(name, value)
        if name in ("direction", "size", "radius"):  # of which its own turn and size make what is said
            M, much = self._itself()
            values = _through(inverse(M), [mul(much, v) for v in values]) if name == "direction" else [_over(v, much) for v in values]
        if not whole:
            _guard_edit(self)
            if name == "aim":
                self._aimed = True
        for tracker, v in zip(trackers, values, strict=True):
            tracker.set_value(v)

    def _taken(self, name: str, value) -> tuple:
        """What a word is given, as its trackers take it."""
        if isinstance(value, ValueTracker):
            value = value.value
        if name == "aim":
            if isinstance(value, Mobject):
                held, one = vars(self).get("_real", self).__dict__, vars(value).get("_real", value)
                held["_shines_at"] = _Things(*(held["_shines_at"].them if is_view(self) else ()), one)
                value = value.get_center() if is_view(value) else value.live.get_center()
            return tuple(as_point(value, "a lamp's aim"))
        if name == "direction":
            v = as_point(value, "a lamp's direction")
            if not any(map(is_expr, v)) and not any(v):
                raise ValueError("a lamp's direction is where its light comes from, not (0, 0, 0)")
            return tuple(fold(c) for c in v)
        if name == "size":
            sides = tuple(value) if isinstance(value, (tuple, list, np.ndarray)) else (value, value)
            sides = tuple(_number("a panel's size=", v) for v in sides)
            if len(sides) != 2 or any(not is_expr(v) and v == 0 for v in sides):
                raise ValueError(f"a panel's size=(width, height) is two lengths above 0, not {value!r}")
            return sides
        if name == "angle":
            v = _number("a lamp's angle=", value)
            if not is_expr(v) and not 0 < v <= _ROUND:
                raise ValueError(f"angle={value!r}: how wide the lamp's cone is from rim to rim, in radians, above 0 and up to a whole turn, `30 * P.DEGREES`")
            return (v,)
        if name == "soft" and self.__dict__.get("_kind") == "ball":
            v = _number("a lamp's soft=", value)
            if not is_expr(v) and v > 1:
                raise ValueError(f"soft={value!r}: the share of the cone, from 0 to 1, over which a lamp's light falls off to its rim")
            return (v,)
        if name == "sky":
            ways, colors, form = _sky_parts(value)
            if form != self._sky_form or len(colors) != len(self._sky_colors):
                raise ValueError(f"a sky goes on in the form it was made in, {_SKY_FORMS[self._sky_form]}{f', {len(self._sky_colors)} of them' if self._sky_form == 'ways' else ''}")
            return tuple(v for some in (ways, colors) for them in some for v in them)
        if name == "reach" and value is None:
            return (0.0,)
        if name == "front":
            return (_number("how far a lamp is before the picture", value, None),)
        if name == "gap":
            return (_number(_GAP, value),)
        return (_number(f"a lamp's {name}", value),)

    def _hang(self, front) -> None:
        """How far before the picture it is, a number, or as far as a place under it (`P.Ground.under`)."""
        self.over = front if isinstance(front, Under) else None
        self._front.set_value(_number("how far a lamp is before the picture", front.z if self.over else front, None))
        if self.over is not None:
            self._front.node.hung = Hung(front.at)

    _nearest = 0.0  # of one without an aim (`place`)

    def _sends(self, sides, far):
        """The lumens that give a lux to a surface facing it, `far` off."""
        if self._kind == "panel":
            return _lumens(*sides, far)
        far = X.maximum(far, self._nearest) if is_expr(far) else max(far, self._nearest)
        return 4 * math.pi * far * far

    @property
    def spreads(self):
        """What the edge of a shadow in a space gains for each unit it comes (`ground.Sheet`)."""
        return SPREADS if self._screens or self._soft is None or self._kind == "ball" else self._soft.value

    @property
    def spreads_there(self):
        """The same for a shadow that goes from one layer of the world to another."""
        return SPREADS_THERE if self._screens or self._soft is None or self._kind == "ball" else self._soft.value

    def spreads_most(self, number) -> float:
        """The most of that in the film, as far as numbers say, `number` what a value is as the film begins: of a play the end, and of what goes otherwise
        what most lamps have."""
        most = number(self.spreads)
        if self._screens or self._soft is None or self._kind == "ball":
            return most
        ends = [c.end if c.kind == "tween" else None for c in self._soft.node.clips("value")]
        if is_expr(self._soft.node.base("value")):
            ends.append(None)
        return max([most, *(float(v) if isinstance(v := e[0] if isinstance(e, tuple) and e else e, (int, float)) else SPREADS for e in ends)])

    def begins(self) -> None:
        """Has the light of one far away come from where it does as the film begins, by its numbers as the script left them: what stands before it is
        hung by that before the compile (`stand`)."""
        if self.far:
            self._lamp.translation = _unit([t.base for t in self._toward])

    def _goes_round(self, value) -> None:
        """Has a play take its direction to another round the upright, the shorter way, as the sun goes, and never through the middle. Of a view."""
        real, trackers, to = self._real, self._values_of("direction"), self._taken("direction", value)
        M, much = self._itself()
        begins = [_over(v, much) for v in _through(M, [t._real.node.read("value", 0, captured=True) for t in trackers])]
        back = inverse(M)
        for t, v in zip(trackers, _through(back, [mul(much, v) for v in to]), strict=True):
            t.set_value(v)

        def way(r, k: int) -> tuple:
            return X.lift(_through(back, [mul(much, v) for v in _round(begins, to, r, real._upright)])[k]), 0.0

        for k, t in enumerate(trackers):
            t.__dict__["_way_there"] = {"value": lambda r, k=k: way(r, k)}

    def _constant(self, name: str, value) -> None:
        if is_view(self) or _IN_CALL and CALL.get() is not None:
            raise FilmHolds(f"a lamp's {name} holds for the whole film: say {name}= where it is made")
        if name == "angular_size" and value is not None:
            value = fold(value)
            if isinstance(value, (tuple, list)):
                value = N.window_size(value, "P.Lamp")
            elif is_expr(value) or isinstance(value, bool) or not isinstance(value, (int, float)) or not 0 <= value <= math.pi:
                raise ValueError(f"angular_size={value!r}: how wide the lamp looks, a number in radians, `2 * P.DEGREES`")
        if name == "casts_shadows" and value is not None and not isinstance(value, (bool, np.bool_)):
            raise ValueError(f"casts_shadows={value!r}: whether what the lamp lights casts shadows, True or False")
        if name == "stands_in" and value is not None:
            if not isinstance(value, Mobject):
                raise ValueError(f"stands_in={value!r}: the thing of the scene that the lamp is in, its bulb or its shade, or None. Several are one in a "
                                 "`P.Group`")
            value = _Things(value)
        if name in _THINGS and value is not None:
            value = tuple(value) if isinstance(value, (tuple, list)) else (value,)
            if not value or not all(isinstance(v, Mobject) for v in value):
                raise ValueError(f"{name}={value!r}: a thing of the scene, or a list of them")
            if self.__dict__["_" + _THINGS[name == "only"]] is not None:
                raise ValueError("only= and exclude= each say what a lamp lights: say one of them")
        _guard_edit(self)
        self.__dict__["_" + name] = _Things(*value) if name in _THINGS and value is not None else value

    def set(self, **words) -> Lamp:
        self._check_units(words)
        return super().set(**words)

    def aim_at(self, thing) -> Lamp:
        """Turns a panel or a cone to shine at a point, a value or an object, which it follows from here on;
        `lamp.animate.aim_at(ball)` turns it to where the ball is as the play begins."""
        self.aim = thing
        return self

    def mirror_in(self, thing, distance=None, *, at=None, camera=None) -> Lamp:
        """Puts it where the camera sees it in `thing` as in a mirror, and has it shine there: `panel.mirror_in(box,
        at=box.get_zenith(), distance=3)` lays a clean highlight there. `at` is a point of the thing, which one flat face does not
        need. `distance` is how far from there the lamp stands, as far as now unless stated; one far away takes the direction.
        The camera is that of the scene made last, or `camera`, as it stands at this line: `lamp.always.mirror_in(...)` keeps the
        lamp there as camera and thing move. One put in place so casts no shadows unless it says `casts_shadows=True`: what an
        upright thing mirrors to a camera above it lies below the floor, which would shut the light out."""
        from .mirror import seen_in

        if self._kind not in ("far", "panel", "ball"):
            raise ValueError(f"mirror_in is for a lamp that lights solids, {PANEL} or {BALL}")
        how = "captured" if is_view(self) else "live" if isinstance(thing, Mobject) and is_view(thing) else "numbers"
        spot, way = seen_in(thing, at, camera, how)
        if not is_view(self):
            self.__dict__["_mirrored"] = True
        if self.far:
            if distance is not None:
                raise ValueError("a lamp far away has no distance: `sun.mirror_in(face)`")
            self.direction = way
            return self
        if distance is None:
            distance = _length(_less(self.get_center(), spot))
        else:
            distance = _number("mirror_in: distance=", distance)
        self.move_to(point([add(p, mul(distance, v)) for p, v in zip(spot, way, strict=True)]))
        self.aim = spot
        return self

    def _lights_copies(self, memo: dict) -> None:
        """What was copied with this copy is what it lights and what it stands in (`copying._name`)."""
        for word in (*_THINGS, "stands_in", "stands_at"):
            if isinstance(held := self.__dict__["_" + word], _Things):
                self.__dict__["_" + word] = _Things(*(memo.get(id(m), m) for m in held.them))

    def _set_paint(self, name: str, value) -> None:
        super()._set_paint(name, value)
        self.__dict__["_plain"] = self.__dict__.get("_plain", True) and name != "fill_color"

    _LIVE_WORDS = ("aim", "aim_at", "set")  # what goes on following an object said to it after a play (`at_line.change`)

    # -- where it stands ---------------------------------------------------------------------------------------------------
    @property
    def _live(self) -> bool:
        if self.__dict__.get("_kind") not in _PLACED or _IN_CALL and CALL.get() is not None:
            return super()._live
        return True

    def stand_on(self, ground, at=None, *, foot=None, above=None, motion_blur=None) -> Lamp:
        """Stands a lamp at a place of a ground of the world, `lamp.stand_on(ground, at=(3, 12), above=2.4)`, and has what is drawn that it is a picture of
        stand on a ground or a level of it, as `screen.stand_on(ground)` does."""
        if self._kind == "picture":
            if self.said_far:
                raise ValueError(ONE_PLACE)
            self.picture.stand_on(ground, at, foot=foot, above=above, motion_blur=motion_blur)
            return self
        if self._kind != "near":
            raise ValueError("stand_on is of a lamp at a place and of what is drawn: a lamp far away, a panel and a sky stand on nothing")
        if isinstance(ground, Surface) and ground.ground.below is None:
            raise ValueError("a lamp stands over a place of a painted ground by `front=ground.under(foot)`")
        return super().stand_on(ground, at, foot=foot, above=above, motion_blur=motion_blur)

    def at_distance(self, *args, **said) -> Lamp:
        if self._kind == "picture":
            raise ValueError("a lamp that is a picture is where that is drawn: give the drawing its distance, `screen.at_distance(12)`")
        if self._kind == "sky":
            raise ValueError("a sky is all round and stands nowhere")
        return super().at_distance(*args, **said)

    @property
    def said_far(self) -> bool:
        """Whether it is said of a picture how far before the drawing it stands, or in what."""
        far = self._front.node
        return self.node.shows.away is not None or self.over is not None or is_expr(z := far.base("value")[0]) or z != 0 or bool(far.clips("value"))

    def _affine_own(self, func, L, about) -> None:
        if self.__dict__.get("_kind") == "sky" and L is not None and not self._live and not any(map(is_expr, (*np.ravel(L), *about))):
            for way in self._sky_ways:  # the numbers turn its ways, and its dot stays
                for tracker, v in zip(way, _through(L, [t.base for t in way]), strict=True):
                    tracker.set_value(v)
            return
        if self.__dict__.get("_kind") != "far" or L is None or self._live or any(map(is_expr, (*np.ravel(L), *about))) or \
                L[0, 0] > 0 and np.array_equal(L, L[0, 0] * np.identity(3)):
            super()._affine_own(func, L, about)
            return
        # The numbers turn its direction. The dot goes along unturned, or its node would turn the direction again.
        at = np.asarray(self.get_center(), float) - about
        self._shift_own(point(L @ at - at))
        for tracker, v in zip(self._toward, _through(L, [t.base for t in self._toward]), strict=True):
            tracker.set_value(v)

    def rotate(self, angle, axis=(0.0, 0.0, 1.0), *, about_point=None, about_edge=None) -> Lamp:
        if about_point is None and about_edge is None and self._no_turn is not None:
            raise NotImplementedError(self._no_turn)
        return super().rotate(angle, axis, about_point=about_point, about_edge=about_edge)

    @property
    def _stands_high(self) -> bool:
        """Whether its height goes onto its node as the film is handed over (`spin.stand_apart`), where a group that holds it finds it."""
        return self.far

    @property
    def _no_turn(self) -> str | None:
        """Why it does not turn about its own middle (`Rotate`)."""
        return ("a panel faces what it is aimed at: turn it by `lamp.aim_at(point)`; its size=(width, height) says which side is the "
                "long one") if self._kind == "panel" else (
            "a small ball of light shines to all sides, and its cone at what it is aimed at: "
            "turn that by `lamp.aim_at(point)`") if self._kind == "ball" else None


@dataclass(eq=False)
class Shows:
    """What a lamp is that is a picture, written on its node as `shows`: the object it was given, what that was made of then, and the surface it stands in."""

    handle: Mobject
    members: tuple
    away: Surface | None = None
    #: How wide its lines are, and where its middle is, as it was drawn when it first was given to something to light (`given.drawn_so`).
    drawn: tuple | None = None

    def under(self, memo: dict) -> Shows:
        """It on a copy that `memo` made: of what was copied with it, also where the group that it was given wasn't, `picture=P.VGroup(red, blue)`."""
        copied = lambda m: any(id(x) in memo for x in m.get_family())  # noqa: E731

        def again(m):
            return memo.get(id(m), m) if id(m) in memo or not copied(m) else Group(*map(again, m._submobjects))

        return Shows(again(self.handle), tuple(memo.get(id(m), m) for m in self.members if id(m) in memo or not copied(m)), self.away, self.drawn)

    def middle(self) -> tuple:
        from palladion.rig.reads import as_it_begins

        try:
            return *(as_it_begins(v) if is_expr(v) else float(v) for v in tuple(self.handle.get_center())[:2]), 0
        except (NotImplementedError, ValueError):  # not known yet
            return 0, 0, 0


def _shown(picture, away, front) -> Shows:
    if not isinstance(picture, Mobject) or isinstance(picture, Lamp):
        raise TypeError(f"a lamp is a picture of something drawn, {_PICTURE}, not of {picture!r}")
    if away is not None and not isinstance(away, Surface):
        raise ValueError("away= of a lamp that is a picture is what it stands in, `away=ground.wall(-1.1)`: how far before the picture it is front= says")
    if away is not None:
        away.ground.space()  # which one in the world refuses
        if front is not None:
            raise ValueError(ONE_PLACE)
    if any(map(is_solid, family := picture.get_family())):
        raise ValueError(DRAWN_ALONE)
    return Shows(picture, tuple(family), away)


_SKY_FORMS = {"one": "one colour, `sky=\"#c9d6e6\"`", "pair": "a pair, above and at the horizon, `sky=(\"#c9d6e6\", \"#8f9aa6\")`",
              "ways": "ways with their colours, `sky=[(P.UP, \"#5a78b8\"), (P.LEFT, \"#ff9a5a\")]`"}


def _sky_parts(value) -> tuple:
    """The ways of a sky, its colours, and which form it was said in."""
    def is_way(v) -> bool:
        return isinstance(v, np.ndarray) or type(v) in (tuple, list) and len(v) in (2, 3) and not any(isinstance(c, (str, tuple, list, np.ndarray)) for c in v)

    colour = lambda v: tuple(_one_color("a sky", v))[:3]  # noqa: E731
    several = type(value) in (tuple, list) and not is_way(value)
    if several and value and all(type(v) in (tuple, list) and len(v) == 2 and is_way(v[0]) for v in value):
        ways = [tuple(fold(c) for c in as_point(v, "a way of a sky")) for v, _ in value]
        if any(not any(map(is_expr, v)) and not any(v) for v in ways):
            raise ValueError("a way of a sky is where its light comes from, not (0, 0, 0)")
        return ways, [colour(c) for _, c in value], "ways"
    if several and len(value) != 2:
        raise ValueError(f"a sky is {', '.join(_SKY_FORMS.values())}, not {value!r}")
    return [], [colour(c) for c in (value if several else (value,))], "pair" if several else "one"


def _sky_of(value) -> tuple:
    ways, colors, form = _sky_parts(value)
    return *(tuple(tuple(map(ValueTracker, them)) for them in some) for some in (ways, colors)), form


def _sky_said(form: str, numbers: list):
    threes = [point(numbers[k:k + 3]) for k in range(0, len(numbers), 3)]
    if form == "one":
        return threes[0]
    half = len(threes) // 2
    return tuple(threes) if form == "pair" else list(zip(threes[:half], threes[half:]))


class Front(ValueTracker):
    """How far a lamp is before the picture. It goes by the place under the lamp until it is given another value."""

    def _set_tracked(self, components: tuple) -> None:
        super()._set_tracked(components)
        self.node.__dict__.pop("hung", None)


@dataclass(eq=False)
class Hung:
    """What a lamp's `front` goes by that was said as `ground.under(at)`, written on that value as `hung`."""

    at: object

    def under(self, memo: dict) -> Hung:
        return Hung(place_in_copy(self.at, memo))


class _Toward(ValueTracker):
    """The first of the three numbers of a direction. A play that gives it a whole direction gives it to all three (`_Direction`)."""

    def set_value(self, value):
        if not is_view(self) or not isinstance(value, (tuple, list, np.ndarray)):
            return super().set_value(value)
        self._vs.view(self._real.node.parent._palladion_lamp)._goes_round(value)
        return self


class _Direction(Vector):
    """The direction of a `lamp` far away: a point like any other, and the words of a tracker."""

    lamp = None  # of what numpy makes of it, a part or a copy

    def __new__(cls, components, lamp: Lamp):
        made = super().__new__(cls, components)
        made.lamp = lamp
        return made

    @property
    def value(self) -> _Direction:
        return self

    def get_value(self) -> _Direction:
        return self

    def set_value(self, value) -> _Direction:
        self.lamp.direction = value
        return self.lamp.direction

    @property
    def animate(self):
        return self.lamp._toward[0].animate


def _round(a, b, r, up: int) -> list:
    """A share `r` of the way from one direction to another, round the axis `up` and by how high each comes from. One that is straight above
    is turned as the other is."""
    ahead, side = (up + 1) % 3, (up + 2) % 3
    level, turn = zip(*((X.sqrt(v[ahead] * v[ahead] + v[side] * v[side]), X.arctan2(v[side], v[ahead])) for v in (a, b)))
    (la, lb), (ta, tb), (ha, hb) = level, turn, (X.arctan2(v[up], flat) for v, flat in zip((a, b), level))
    long = [X.sqrt(flat * flat + v[up] * v[up]) for v, flat in zip((a, b), level)]
    ta, tb = X.where(la > 1e-9 * long[0], ta, tb), X.where(lb > 1e-9 * long[1], tb, ta)
    far = X.arctan2(X.sin(tb - ta), X.cos(tb - ta))
    turn, high, size = ta + r * far, ha + r * (hb - ha), long[0] + r * (long[1] - long[0])
    out = [size * X.sin(high)] * 3
    out[ahead], out[side] = size * X.cos(high) * X.cos(turn), size * X.cos(high) * X.sin(turn)
    return out


class _Drawn:
    """A node's turn and size for `linear_of`, as `read` has them, but for what is said `instead`."""

    def __init__(self, node, read=None, **instead):
        self.node, self.read, self.instead = node, read or (lambda n, prop: n.current(prop)), instead

    def current(self, prop: str):
        v = self.instead[prop] if prop in self.instead else self.read(self.node, prop)
        return v[0] if isinstance(v, tuple) and len(v) == 1 else v


def _through(M, v) -> list:
    return [_dot(row, v) for row in np.asarray(M).tolist()]


def _over(v, k):
    """`v / k`, and `v` where `k` is 0."""
    if is_expr(k):
        return v / X.where(k > 0, k, 1.0)
    return v if k in (0, 1) else fold(v / k)


def _larger(M):
    """How many times larger a turn and stretch draws a panel, in the middle of its axes: by its nine numbers, or a size's three."""
    if any(map(is_expr, of := np.ravel(M).tolist())):
        return X.sqrt(sum((mul(v, v) for v in of[1:]), mul(of[0], of[0])) / 3)
    k = math.sqrt(sum(float(v) ** 2 for v in of) / 3)
    return 1.0 if abs(k - 1) < 1e-12 else k


def _even(M) -> bool:
    """Whether it stretches all ways alike."""
    if any(map(is_expr, np.ravel(M).tolist())):
        return False
    square = np.asarray(M, float).T @ np.asarray(M, float)
    return bool(np.abs(square - square[0, 0] * np.identity(3)).max() <= 1e-9 * square[0, 0])


class _Things:
    """Objects a lamp was given and does not hold: a copy of the lamp does not copy them."""

    def __init__(self, *them):
        self.them = them

    def nodes(self) -> list:
        """Those of them and of all that is in them."""
        return [x.node for m in self.them for x in vars(m).get("_real", m).get_family() if x.node is not None]


def _unit(v) -> tuple:
    x, y, z = v
    far = X.sqrt(x * x + y * y + z * z)
    return x / far, y / far, z / far


# -- as the package is written ---------------------------------------------------------------------------------------------
def _lamps(nodes) -> list[Lamp]:
    """The lamps whose dots are among `nodes`. What stands in for a dot while a line edits it names the lamp too, and is none."""
    return [lamp for n in nodes if (lamp := n.__dict__.get("_palladion_lamp")) is not None and lamp.node is n]


def _outer(node, root) -> list:
    """The node and those round it, but for the scene's root."""
    out = []
    while node is not None and node is not root:
        out.append(node)
        node = node.parent
    return out


def place(core, compiler) -> None:
    """Before the compile: a colour nobody said, and the aim of a panel without one, by what the scene shows."""
    if not _MADE[0]:
        return
    order = lighting.preorder(core.root)
    lamps = _lamps(n for n, _ in order)
    for top in compiler.outside():
        more = lighting.preorder(top)
        lamps += _lamps(n for n, _ in more)
        order += [(n, parent + len(order) if parent >= 0 else 0) for n, parent in more]
    for lamp in lamps:
        lamp._upright = 1
    if not lamps or lighting.first_lit(order) is None:
        return
    middle = wide = None
    for lamp in lamps:
        if lamp.far:
            lamp.node.in_space, lamp._upright = True, 2
            if lamp._plain:
                lamp.node.fill_color = WHITE
        elif lamp._kind in _PLACED and not lamp._aimed:
            if middle is None:
                if (camera := core.default_camera and core.default_camera(order)) is not None:
                    order.append((camera, 0))
                middle, wide = lighting._seen(order)
            lamp._nearest = NEAREST * wide
            for tracker, v in zip(lamp._aim, middle, strict=True):
                tracker.node.value = float(v), 0.0


def stand(compiler) -> None:
    """Once every clip is written: the lights of the scene's lamps on its solids, and where its drawings have theirs."""
    if not _MADE[0]:
        return
    core = compiler.core
    order = lighting.preorder(core.root)
    for n, _ in order:
        d = next((d for d in getattr(n, "drawings", ()) if any(
            end.node is not None and "_palladion_lamp" in end.node.__dict__ for end in (d.source, d.target))), None)
        if d is not None:
            raise SceneInvalid("a lamp is no shape, so it does not turn into another: `P.FadeTransform(a, b)`, or move the one there and "
                               "say the other's numbers, `a.animate.move_to(b).set(strength=2, aim=ball)`", d.site)
    uses = [lamp for n, _ in order if (lit := n.__dict__.get("lit")) is not None for lamp in lit.lamps]
    given = {id(lamp) for n, _ in order if (lit := n.__dict__.get("lit")) is not None for lamp in lit.wide}
    for lamp in {id(x): x for x in (*_lamps(n for n, _ in order), *uses)}.values():
        core.enroll((_outer(lamp.node, core.root) or [core.root])[-1])  # it may stand in what is not on the scene
        if lamp.wide:
            continue
        if lamp.far:
            lamp._lamp.translation = _unit([_now(t) for t in lamp._toward])
        if lamp._unit is not None:
            much = lamp._shown(mul(_now(lamp._strength), lamp._much.value))
            lamp._lamp.gain = much / (ONE if lamp._unit == "illuminance" else _flat_power(lamp))
        burns = () if lamp._unit is None else (lamp._strength,)
        ball = (lamp._radius, lamp._angle, lamp._soft) if lamp._kind == "ball" else ()
        for t in (*burns, *getattr(lamp, "_toward", ()), *getattr(lamp, "_sides", ()), *ball, *getattr(lamp, "_aim", ()),
                  *(vars(lamp)["_" + word] for word in _SHARES if lamp._kind != "near")):
            if t.node.parent is lamp.node:  # one that something reads comes back by itself
                lamp.node.children.remove(t.node)
                t.node.parent = None
    made: dict[int, Light] = {}  # by the id of the lamp's node
    if lighting.first_lit(order) is None:
        _tell(core, order, made)
        return
    of_drawings, used = compiler.__dict__.get("_for_drawings", ()), {id(lamp) for lamp in uses}
    eye = None
    for lamp in _lamps(n for n, _ in order):
        if id(lamp.node) in of_drawings:  # it was put here for a drawing alone (`light.place`)
            continue
        if lamp.wide:
            if id(lamp) not in given:
                raise SceneInvalid(f"a lamp that is {'a picture' if lamp._kind == 'picture' else 'a sky'} lights drawings alone, those it is given to, `fox.set_light(lamp)`. "
                                   f"For solids, {PANEL}, or {FAR}", lamp.node.site)
            continue
        if lamp._kind == "near":
            if id(lamp) not in used and lamp._front.base == 1.5 and lamp._reach.base == 0:
                raise SceneInvalid(f"a lamp for solids has a radius=, {BALL}, or a size=, {PANEL}, or is far away, {FAR}: this one lights "
                                   "drawings alone, those it is given to, `fox.set_light(lamp)`", lamp.node.site)
            continue
        if any(isinstance(n, Copies) for n in _outer(lamp.node, core.root)):
            raise SceneInvalid("a lamp in what P.Copies draws many times would be a lamp for each row, which is not drawn yet: light "
                               "the copies by one that is not among them, or make each, `P.Group(*(P.Lamp(at, radius=.05) for at in "
                               "spots))`", lamp.node.site)
        _refuse_flat(lamp)
        if lamp._screens:
            raise SceneInvalid(f"{lamp._screens[0].word}= gives a shape to a lamp's light on drawings, and one that is on the scene lights its solids, "
                               "which don't take that yet. Stand the thing itself before the lamp among the solids, where it casts its shadow; one "
                               "that is for a drawing alone needn't be added", lamp.node.site)
        if lamp._soft is not None and lamp._kind != "ball" and id(lamp) not in used:
            raise SceneInvalid("soft= is of the shadows on a drawing's ground: how soft those of solids are angular_size= says, how wide the lamp looks",
                               lamp.node.site)
        at = _Place(compiler, lamp, {id(n) for n, _ in order})
        core.root.add(light := at.light())
        made[id(lamp.node)] = light
        if id(lamp) in used:
            eye = eye or _Eye(core, order)
            eye.show(lamp, at)
        else:
            lamp.node.children.remove(lamp._lamp)
            lamp._lamp.parent = None
    _tell(core, order, made)


def told_of() -> None:
    """A material is told of a lamp."""
    _MADE[0] = True


def _tell(core, order, made: dict) -> None:
    """Has the materials that are told of lamps (`ShaderMaterial(lamps=)`) name the lights of these. A thing that was copied with a lamp
    (`copying._name`) goes by the copy where that is on the scene: it then wears a shader of its own, whose numbers are the other's."""
    lit = {id(n) for n, _ in order if isinstance(n, Light)}
    worn: dict = {}
    for n, _ in order:
        of = getattr(n, "shader", None)
        if of is None or not of.lamps:
            continue
        copied, lights = {id(a): b for a, b in n.__dict__.get("_palladion_lamps", ())}, []
        for lamp in of.lamps:
            found = (made.get(id(x), x if id(x) in lit else None) for x in (copied.get(id(lamp)), lamp))
            if (light := next((x for x in found if x is not None), None)) is None:
                raise SceneInvalid(f"{of.type_name} {of.type_of!r} follows the lamp made at {lamp.site[0]}:{lamp.site[1]}, which is not in the "
                                   "scene: add it, `scene.add(lamp)`", of.site)
            lights.append(light)
        worn.setdefault(id(of), (of, {}))[1].setdefault(tuple(map(id, lights)), (tuple(lights), []))[1].append(n)
    for of, by in worn.values():
        (first, _), *others = by.values()
        for lights, wearers in others:
            values = [ShaderValue(v.field, v.element, v.size) for v in of.children]
            for one, v in zip(values, of.children, strict=True):
                one.value, one.site = _own(v, "value"), v.site
            own = Shader(of.source, of.type_of, *values, textures=of.textures, samplers=of.samplers, material=True, lamps=lights,
                         type_name=of.type_name)
            own.site = of.site
            for n in wearers:
                n.shader = own
        core.enroll(of)
        of.lamps = first


def settle(core, compiler) -> None:
    """Last: a lamp of solids is written as the place it is, and no dot, where nothing asks for the dot's box."""
    if not _MADE[0]:
        return
    lit = [n for n in core.root.children if isinstance(n, Light) and n.filled]
    if not lit:
        return
    from palladion.timeline.presence import _reads_in_scene

    reads = _reads_in_scene(core.root, compiler.extra_exprs)
    boxed = {id(r.node) for r in reads if r.channel in ("anchor_box", "points_box")}
    for node in (n.of for n in lit):
        if any(id(n) in boxed for n in _outer(node, None)) or any(c.kind == "warp" for c in node.clips()):
            continue
        node.draws_nothing({r.property for r in reads if r.node is node and r.channel == "property"})


def _refuse_flat(lamp: Lamp) -> None:
    from palladion.three_d.camera import _drawn

    for thing in (*lamp._stands_at.them, *lamp._shines_at.them):
        if _drawn(thing):
            raise SceneInvalid(f"a lamp shines among solids by a place in the world, and {thing!r} is a flat drawing, which lies over the "
                               "picture and has none: give it the point, or a solid", lamp.node.site)


# -- numbers, or what the engine works out ---------------------------------------------------------------------------------
def _still(node, *props: str) -> bool:
    """Whether numbers say these for the whole film."""
    return not any(node.clips(p) for p in props) and not any(
        isinstance(v, Expr) for p in props for v in _base(node, p))


def _base(node, prop: str) -> tuple:
    v = node.base(prop)
    return tuple(v) if isinstance(v, tuple) else (v,)


def _own(node, prop: str) -> tuple:
    """A property: numbers, where it stays, else as the engine has it at each moment."""
    v = _base(node, prop)
    return tuple(map(float, v)) if _still(node, prop) else tuple(node.read(prop, k) for k in range(len(v)))


def _now(tracker):
    return _own(tracker.node, "value")[0]


def _burns(lamp: Lamp):
    """How strong it is, in its unit where it has one."""
    return _now(lamp._strength) if lamp._unit is None else mul(_now(lamp._much), _now(lamp._strength))


def _dot(a, b):
    return add(add(mul(a[0], b[0]), mul(a[1], b[1])), mul(a[2], b[2]))


def _length(v):
    return X.sqrt(_dot(v, v)) if any(map(is_expr, v)) else math.sqrt(_dot(v, v))


def _less(a, b) -> list:
    return [add(x, mul(-1.0, y)) for x, y in zip(a, b, strict=True)]


def _linear(c):
    return X.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4) if is_expr(c) else srgb_to_linear((c,))[0]


def _lumens(width, height, distance):
    """What a panel sends out that gives a lux to a surface facing it, `distance` before its middle (`lighting.on_the_axis`)."""
    if not any(map(is_expr, (width, height, distance))):
        return math.pi * width * height / lighting.on_the_axis(width, height, distance)
    a, b = width / 2 / distance, height / 2 / distance
    p, q = X.sqrt(1 + a * a), X.sqrt(1 + b * b)
    return math.pi * width * height / (2 * (a / p * X.arctan(b / p) + b / q * X.arctan(a / q)))


def _flat_power(lamp: Lamp) -> float:
    """The lumens of a panel or a small ball that lights drawings as `strength=1` does: from where it stands before the picture."""
    start = lighting._Start()
    try:
        z = max(abs(float(start.component(lamp.node, N.P.Translation, 2))), .1)
        return ONE * lamp._sends([float(start.component(t.node, N.P.Value, 0)) for t in getattr(lamp, "_sides", ())], z)
    except (lighting._Unknown, RecursionError):
        raise SceneInvalid("a lamp's power= on drawings needs a place and a size that are numbers: say strength=", lamp.node.site) from None


class _Place:
    """How one lamp stands in the world, at each moment."""

    def __init__(self, compiler, lamp: Lamp, there: set):
        self.compiler, self.lamp, self.node, self.there = compiler, lamp, lamp.node, there
        self.round = _outer(lamp.node, compiler.core.root)
        self.still = all(_still(n, *_PLACING) and n.layout_item is None and not isinstance(n.parent, N._Container) for n in self.round)
        self.w = self._matrix() if self.still else [self.node.read_world(k) for k in range(16)]
        self.at = self.w[12:15]
        if lamp.far:
            v = [_now(t) for t in lamp._toward]
            self.back = [_dot(v, (self.w[k], self.w[4 + k], self.w[8 + k])) for k in range(3)]
            if not all(_still(n, "scale") for n in self.round):  # shrunk to nothing, it keeps its direction
                much = _dot(self.back, self.back)
                for n in self.round:
                    v = _through(linear_of(_Drawn(n, _own, scale=(1.0, 1.0, 1.0), skew=(0.0, 0.0, 0.0))), v)
                self.back = [X.where(much > 0, a, b) for a, b in zip(self.back, v, strict=True)]
        else:
            self.aim = [_now(t) for t in lamp._aim]
            self.back = _less(self.at, self.aim)

    def _matrix(self, start=None) -> list[float]:
        start, m = start or lighting._Start(), np.eye(4)
        for n in self.round:
            m = start.placed(n) @ m
        return [float(v) for v in m.T.ravel()]

    def _shown(self) -> tuple:
        """Whether it shows, and how far it has not faded."""
        on, much = 1.0, _own(self.node, "stroke_opacity")[0]
        for n in self.round:
            on = mul(on, _own(n, "visible")[0])
            much = mul(mul(much, _own(n, "opacity")[0]), _own(n, "layer_opacity")[0])
        return on, much

    def _larger(self, w=None):
        """How many times its own size the groups that hold it draw it."""
        if w is None and not self.still and all(_still(n, "scale", "skew") for n in self.round):
            sizes = [linear_of(_Drawn(n, _own, **_UNTURNED)) for n in self.round]
            if sum(not _even(M) for M in sizes) < 2:  # each by itself then says how much larger, however they turn
                return math.prod(map(_larger, sizes))
        w = w or self.w
        return _larger((*w[0:3], *w[4:7], *w[8:11]))

    def light(self) -> Light:
        lamp, (on, fades) = self.lamp, self._shown()
        much = mul(_burns(lamp), fades)
        things = {word: held.nodes() for word in _THINGS if (held := getattr(lamp, "_" + word)) is not None}
        if lamp.far:
            out = Light(kind="directional", angular_size=lamp._angular_size, casts_shadows=lamp.casts_shadows, **things)
            out.illuminance = mul(much, ONE if lamp._unit is None else 1.0)
        elif lamp._kind == "ball":
            out = self._ball(things)
            out.translation, out.power = tuple(self.at), self._sends_now(much)
        else:
            sides, grown = [_now(t) for t in lamp._sides], self._larger()
            sides = [mul(v, grown) for v in sides]
            fixed = not any(map(is_expr, sides))
            out = Light(kind="rectangle", size=sides if fixed and min(sides) > 0 else (1.0, 1.0), casts_shadows=lamp.casts_shadows, **things)
            if not fixed:
                out.scale = (*(X.maximum(v, 1e-4) for v in sides), 1.0)
            out.translation = tuple(self.at)
            out.power = self._sends_now(much)
        for word in _SHARES:
            if is_expr(share := _now(getattr(lamp, "_" + word))) or share != 1:
                setattr(out, word, share)
        self._turn(out)
        if is_expr(on) or on != 1:
            out.visible = on
        color = _own(self.node, "fill_color")
        out.color = tuple(_linear(c) for c in color)
        out.filled, out.of, out.site = True, self.node, self.node.site
        out.key, self.node.key = self.node.key, None  # what the author named is the light
        return out

    def _sends_now(self, much):
        """The lumens of one at a place that burns so strongly."""
        return much if self.lamp._unit == "power" else mul(much, mul(ONE if self.lamp._unit is None else 1.0, self._measured()))

    @staticmethod
    def _to_all_sides(angle) -> bool:
        """Whether a ball shines to all sides, and so has no way that it is turned."""
        return not is_expr(angle) and angle == _ROUND

    def _ball(self, things: dict) -> Light:
        lamp = self.lamp
        radius, angle, soft = mul(_now(lamp._radius), self._larger()), _now(lamp._angle), _now(lamp._soft)
        cone = {} if self._to_all_sides(angle) else {
            "cone": X.minimum(X.maximum(angle, 1e-3), _ROUND) if is_expr(angle) else angle, "softness": X.minimum(soft, 1.0) if is_expr(soft) else soft}
        holds, casts = lamp._holder(), lamp.casts_shadows
        # What it is placed at may be a point that is not in the scene; what somebody names has to be.
        node = holds.node if holds is not None and casts and (lamp._stands_in is not _AT or id(holds.node) in self.there) else None
        return Light(kind="ball", radius=radius, stands_in=node, casts_shadows=casts, **cone, **things)

    def _turn(self, out: Light) -> None:
        if self.lamp._kind == "ball" and self._to_all_sides(_now(self.lamp._angle)):
            return
        z = self.back
        if not any(map(is_expr, z)):
            far = _length(z)
            if not far > 0:
                raise SceneInvalid("the lamp stands at the point it is to shine at: place it before that", self.node.site)
            out.rotation = lighting._facing(np.array(z) / far)
            return
        out.rotation = direction_turn(z, _length(z))
        if not self.lamp.far:  # its width level
            x, y = z[0], mul(-1.0, z[1])
            upright = add(mul(x, x), mul(y, y)) <= 1e-12 * _dot(z, z)
            out.angle = X.where(upright, 0.0, X.arctan2(x, y))

    # -- the light it is measured by ---------------------------------------------------------------------------------------
    def _measured(self):
        """The lumens that give one lux where it is aimed at as it comes on."""
        comes = self._comes_on()
        if (given := self._as_given(comes)) is not None:
            return given
        lamp, core = self.lamp, self.compiler.core
        during = core.timeline if comes is None else comes[1].interval

        def lumens(captured: bool):
            of = lambda t: t.node.read("value", 0, captured=captured)  # noqa: E731
            w = [self.node.read_world(k, captured=captured) for k in range(16)]
            grown = _larger((*w[0:3], *w[4:7], *w[8:11]))
            sides = [X.maximum(of(t) * grown, 1e-4) for t in getattr(lamp, "_sides", ())]
            return lamp._sends(sides, X.maximum(_length(_less(w[12:15], [of(t) for t in lamp._aim])), 1e-4))

        if during is None:  # a still scene
            return lumens(False)
        made = Tracker()
        made.value = 1.0, 0.0
        made.site = self.node.site
        made.progress("value", lambda *_: (lumens(True), 0.0), during=during, site=self.node.site)
        return made.read("value")

    def _comes_on(self) -> tuple | None:
        """The item that first brings it on, and the clip that does; None where it is there from the first frame."""
        by = self.compiler.__dict__.get("_presence_writers", {})
        for n in self.round:
            hidden = n.base("visible")
            if isinstance(hidden, Expr) or hidden != 0:
                continue
            for clip, item in zip(n.clips("visible"), by.get((id(n), "visible"), ())):
                if clip.end == (1.0,):
                    return item, clip
        return None

    def _as_given(self, comes) -> float | None:
        """The same from the numbers the script gave, where nothing had moved by then."""
        lamp, values = self.lamp, [t.node for t in (*getattr(self.lamp, "_sides", ()), *self.lamp._aim)]
        if comes is not None and not all(self._not_yet(n, p, comes[0]) for n, props in (
                *((n, _PLACING) for n in self.round), *((v, ("value",)) for v in values)) for p in props):
            return None
        if any(n.layout_item is not None or isinstance(n.parent, N._Container) for n in self.round):
            return None
        start = lighting._Start()
        try:
            w = self._matrix(start)
            sides, aim = ([float(start.component(t.node, N.P.Value, 0)) for t in ts] for ts in (getattr(lamp, "_sides", ()), lamp._aim))
        except (lighting._Unknown, RecursionError):
            return None
        far, grown = _length(_less(w[12:15], aim)), self._larger(w)
        return lamp._sends([max(v * grown, 1e-4) for v in sides], far) if far > 0 or lamp._nearest and lamp._kind == "ball" else None

    def _not_yet(self, node, prop: str, item) -> bool:
        """Whether `prop` is the number it was given until `item`, which brings the lamp on, is over."""
        if any(isinstance(v, Expr) for v in _base(node, prop)):
            return False
        if not node.clips(prop):
            return True
        c = self.compiler
        by = c.writers(node, prop)
        return bool(by) and all(w is item or c._holds(item, w) or c.before(item, w) for w in by)


class _Eye:
    """The scene's first camera, by which a drawing's light comes from where a lamp of the world is seen."""

    def __init__(self, core, order):
        node = next((n for n, _ in order if isinstance(n, Camera)), None) or core.default_camera(order)
        self.half = float(core.frame_size[1]) / 2
        still = all(_still(n, *_PLACING) for n in _outer(node, core.root))
        w = [float(v) for v in _matrix_of(node, core.root).T.ravel()] if still else [node.read_world(k) for k in range(16)]
        self.right, self.up, self.back, self.at = w[0:3], w[4:7], w[8:11], w[12:15]
        self.wide = node.projection == N.fb.Projection.Orthographic
        self.fov = _own(node, "ortho_height" if self.wide else "vertical_fov")[0]
        self.root = core.root

    def show(self, lamp: Lamp, place: _Place) -> None:
        """Puts what lights the drawings where the camera sees the lamp, as large as things are at what it is aimed at."""
        out = lamp._lamp
        out.parent.children.remove(out)
        out.parent = None
        if lamp.far:
            out.translation = _unit([_dot(place.back, a) for a in (self.right, self.up, self.back)])
        else:
            v = _less(place.at, self.at)
            deep = mul(-1.0, _dot(_less(place.aim, self.at), self.back))
            if self.wide:
                k = 2 * self.half / self.fov
            else:
                tan = X.tan(self.fov / 2) if is_expr(self.fov) else math.tan(self.fov / 2)
                k = self.half / (tan * (X.maximum(deep, 1e-3) if is_expr(deep) else max(deep, 1e-3)))
            out.translation = mul(k, _dot(v, self.right)), mul(k, _dot(v, self.up)), mul(k, add(deep, _dot(v, self.back)))
        on, fades = place._shown()
        much = mul(mul(_burns(lamp), fades), on)
        out.gain = much if lamp._unit is None else much / (ONE if lamp._unit == "illuminance" else mul(ONE, place._measured()))
        self.root.add(out)


def _matrix_of(node, root) -> np.ndarray:
    start, m = lighting._Start(), np.eye(4)
    for n in _outer(node, root):
        m = start.placed(n) @ m
    return m
