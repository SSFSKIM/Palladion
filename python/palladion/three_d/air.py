"""Light and mist in the air of a 3D scene (C12): a halo round a lamp, a haze over everything, fog that lies low, a cloud.

Light has a `strength` and adds to what is seen through it; mist has an `opacity` and covers what is seen through it, in its
own colour. Neither has a surface: solids, glass and signs stand in them, before them and behind them, and they may be moved,
sized, coloured and faded as solids are. They throw no shadow, and no mirror shows them yet."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Density, Table, Tracker
from palladion.core.nodes import CloudLook
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.ir import schema_fb as fb
from palladion.mobject.collection import Group
from palladion.mobject.frame import Hull, is_live, map_points, matrix_quaternion, mul, numbers
from palladion.mobject.values import as_middle, as_point, fold, is_expr
from palladion.rows import Rows
from palladion.theme import constants as C
from palladion.theme.colors import WHITE
from palladion.theme.colors import color as _color

from . import shapes
from .clouds import KINDS, Puffs, _Lot, bank, named
from .coloring import SpaceHandle
from .solids import _between, _refuse, _size

_LAMP = 0.08  # the radius of a halo's bright middle, of its own


_SAYS = {"strength": "2 for twice as bright", "density": "3 for three times as dense", "amount": "0 for none", "age": "2 for gone; 0 is nothing of it yet"}


def _strength(value, what: str, name: str = "strength"):
    v = fold(value)
    if not is_expr(v) and not (isinstance(v, float) and math.isfinite(v) and v >= 0):
        _refuse(f"{what}({name}={value!r}): from 0 up, 1 as it is made, {_SAYS[name]}, or what follows a value")
    return v


def _share(value, what: str, name: str):
    v = fold(value)
    if not is_expr(v) and not (isinstance(v, float) and 0 <= v <= 1):
        _refuse(f"{what}({name}={value!r}): from 0 to 1, or what follows a value")
    return v


class InTheAir(SpaceHandle):
    """Light or mist: what has a colour, a size and a place, and no surface."""

    def __init__(self, node: Density, color, *, unlit: bool = False):
        if color is not None:
            node.base_color = _color(color)
        if unlit:
            node.domain = fb.RadiometricDomain.DisplayReferred
        super().__init__(node)


class _Shining(InTheAir):
    """What adds light, as much as its `strength` says."""

    @property
    def strength(self):
        """How bright it is: 1 as it is made, 0 not at all. It is animated as a place is: `lamp.animate.set(strength=2)`."""
        return self._get_number("strength")

    @strength.setter
    def strength(self, value) -> None:
        self._set_number("strength", _strength(value, type(getattr(self, "_real", self)).__name__))


class Halo(_Shining):
    """Light in the air round `center`, as a lamp has in a room that is not quite clear: bright in the middle, less and less
    towards `radius`, and none there. `strength=2` is twice as bright; `lamp` is how much of the radius its bright middle takes.
    It lights nothing: put a Light there for that. In a scene that is lit its colour is a light's; `unlit=True` shows it as it
    is, as a drawing's."""

    _HULL = Hull(((0., 0., 1.),))

    def __init__(self, center=C.ORIGIN, radius=1, color=WHITE, *, strength=1, lamp=_LAMP, opacity=None, unlit: bool = False, key: str | None = None):
        what = type(self).__name__
        r = _size(radius, what, "radius")
        core = _share(lamp, what, "lamp")
        if is_expr(core) or not core:
            _refuse(f"{what}(lamp={lamp!r}): the share of its radius that its bright middle takes, a number above 0 and up to 1")
        node = Density(kind="halo", core=core, key=key, type_name=what)
        node.translation, node.scale = tuple(as_middle(center, what)), (r, r, r)
        node.strength = _strength(strength, what)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node, color, unlit=unlit)

    def _points(self) -> np.ndarray:
        return shapes.sphere(16).mesh[0].reshape(-1, 3)


_POINT = 2.5 / 1080  # a point's radius as a share of the frame's height, and
_PEAK = 1e4          # the strength from which on it grows, as the engine has them (view3d/src/air.cpp)


class PointSource(_Shining):
    """A point of light at `at`: a star, a far lamp, a spark, a welding arc. The same word in space and on a drawing.

    `strength` is how much light reaches the camera from it. 1 is the most that is still a point, a white dot that shows no
    glare; above that the camera's glow and glare say how bright it is, `scene.camera.set(bloom=1, glare=1)`: 300 is the
    brightest star of a night, 1e4 a welding arc, whose veil lies over its surroundings, and 1e6 a supernova, which whitens the
    frame. It may follow a value: `star.animate.set(strength=1e6)`.

    It is as large and as bright in the picture however far it is, where a `Halo` shrinks into the distance; so it needs a place
    and no size. `scale(2)` makes the dot twice as wide. A longer lens shows the same light on a smaller piece of the sky, and so
    more of its glare. It is as steady while it moves at every size of the output. Solids hide it, and it lights nothing: a Light
    stands beside it for that. Without a camera's finish a flat drawing holds no light above white, and 1 is its most."""

    _HULL = Hull(((0., 0., 0.),))

    def __init__(self, at=C.ORIGIN, strength=1, color=WHITE, *, opacity=None, key: str | None = None):
        what = type(self).__name__
        node = Density(kind="point", key=key, type_name=what)
        node.translation = tuple(as_point(at, "at"))
        node.strength = _strength(strength, what)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node, color)
        node.add(_drawn_point(node))

    def _points(self) -> np.ndarray:
        return np.zeros((1, 3))


def _drawn_point(of: Density):
    """What stands for a point of light in a flat scene (package.fbs DensityKind.Point): the same ball as a drawing, whose colours
    fall as a light does that is `(1 - r^2)^2.5`, and which adds to what is below it."""
    from palladion.geometry import Circle
    from palladion.paint import RadialGradient
    from palladion.theme import current_theme
    from palladion.theme.colors import LiveColor

    encoded = LiveColor(X.where(v <= .0031308, 12.92 * v, 1.055 * X.maximum(v, 1e-9) ** (1 / 2.4) - .055) for v in (of.read("base_color", k) for k in range(3)))
    stops = {r: (encoded, 1 - r * r) for r in (k / 8 for k in range(9))}
    dot = Circle(radius=_POINT * current_theme().frame_height, stroke_width=0, fill_opacity=1, fill_color=RadialGradient(stops, mix="srgb"), blend="plus").node
    strength = of.read("strength", 0)
    dot.brightness = X.minimum(strength, _PEAK)
    size = X.sqrt(X.maximum(strength / _PEAK, 1.0))
    dot.scale = (size, size, 1.0)
    dot.casts = "glow"  # it has no extent of its own, and no word reaches it
    return dot


class LightCone(_Shining):
    """The light of a lamp seen in the air, from the point `at` to the point `to`, where it is `radius` wide and ends softly. It is
    brighter towards the lamp, whose own radius is the share `lamp` of that. With `lamp=1` it is a beam, as wide everywhere. It
    lights nothing, and what stands in it throws no shadow into it."""

    _HULL = Hull(((0., 1., 0.), (1., 1., 0.)))

    def __init__(self, at, to, radius=1, color=WHITE, *, strength=.4, lamp=.05, opacity=None, unlit: bool = False, key: str | None = None):
        what = type(self).__name__
        r, core = _size(radius, what, "radius"), _share(lamp, what, "lamp")
        if is_expr(core) or not core:
            _refuse(f"{what}(lamp={lamp!r}): the lamp's radius as a share of the cone's, a number above 0 and up to 1, where it is a beam")
        place, _, turn, length, _ = _between(at, to, what)
        node = Density(kind="cone", core=core, key=key, type_name=what)
        node.translation, node.rotation, node.scale = tuple(place), tuple(turn), (r, r, length)
        node.strength = _strength(strength, what)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node, color, unlit=unlit)

    def _points(self) -> np.ndarray:
        core, ring = self.node.core, shapes.sphere(32).mesh[0].reshape(-1, 3)
        ring = ring[np.abs(ring[:, 2]) < 1e-6] if (np.abs(ring[:, 2]) < 1e-6).any() else np.array([[1., 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0]])
        return np.concatenate([ring * (core, core, 0), ring * (1, 1, 0) + (0, 0, 1)])


class LightShaft(_Shining):
    """The light that falls through a `window` into air that is not quite clear: along `direction`, for `length`, where it ends
    softly. The window is a thin `P.Box`, its pane, or the four corners of a rectangle in the scene, in order; `soft` is the share of
    it that the sides take to rise. The direction may follow a value, as the sun does. It lights nothing, and what stands in it throws
    no shadow into it."""

    def __init__(self, window, direction, length=5, color=WHITE, *, strength=.3, soft=.1, opacity=None, unlit: bool = False,
                 key: str | None = None):
        what = type(self).__name__
        far, side = _size(length, what, "length"), _share(soft, what, "soft")
        if is_expr(side) or not side:
            _refuse(f"{what}(soft={soft!r}): the share of the window that its light's sides take to rise, a number above 0 and up to 1")
        middle, turn, half = _window(window, what)
        d = as_point(direction, "direction")
        size = X.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) if is_live(*d) else float(np.linalg.norm(d.astype(float)))
        if not is_live(*d) and not size:
            _refuse(f"{what}(direction={direction!r}) has no direction: its length is 0")
        x, y, z = (fold(sum((float(turn[k, j]) * d[k] for k in range(3)), 0.0) / size) for j in range(3))  # as the window has them
        if not is_expr(z) and abs(z) < .02:
            _refuse(f"{what}(direction={direction!r}) runs along the window, through which nothing falls then")
        z = X.where(abs(z) < .02, .02, z) if is_expr(z) else z
        node = Density(kind="shaft", core=side, key=key, type_name=what)
        node.translation, node.rotation = tuple(middle), matrix_quaternion(turn)
        node.scale, node.skew = (*half, mul(far, z)), (0., fold(x / z), fold(y / z))
        node.strength = _strength(strength, what)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node, color, unlit=unlit)

    def _points(self) -> np.ndarray:
        return np.array([(x, y, z) for x in (-1., 1.) for y in (-1., 1.) for z in (0., 1.)])


def _window(window, what: str) -> tuple:
    """A rectangle's middle, the turn whose columns are its two sides and what stands on it, and half its sides."""
    if isinstance(window, SpaceHandle):
        if not numbers(window.node):
            _refuse(f"{what}(window={window!r}): a window that moves by a value: give its corners as they stand, and move the light with it")
        low, high = (window._points().min(0), window._points().max(0))
        at = np.array([[(high if (k >> j) & 1 else low)[j] for j in range(3)] for k in range(8)])
        p = np.asarray(map_points(window.node, at)[0][0], float)
        sides = [p[1] - p[0], p[2] - p[0], p[4] - p[0]]
        k = int(np.argmin([np.linalg.norm(s) for s in sides]))  # the thinnest is what stands on it
        a, b = sides[(k + 1) % 3], sides[(k + 2) % 3]
        middle = p.mean(0)
    else:
        try:
            p = np.array([as_point(c, "a window's corner") for c in window], float)
        except (TypeError, ValueError):
            p = np.zeros((0, 3))
        if p.shape != (4, 3):
            _refuse(f"{what}(window={window!r}): a thin P.Box, or the four corners of a rectangle, in order")
        a, b, middle = p[1] - p[0], p[3] - p[0], p.mean(0)
        if np.linalg.norm(p[2] - p[1] - b) > 1e-3 * np.linalg.norm(b) or abs(a @ b) > 1e-3 * np.linalg.norm(a) * np.linalg.norm(b):
            _refuse(f"{what}(window={window!r}): the corners are of no rectangle, or not in order round it")
    la, lb = float(np.linalg.norm(a)), float(np.linalg.norm(b))
    if not la or not lb:
        _refuse(f"{what}(window={window!r}): it has no size")
    u, v = a / la, b / lb
    return middle, np.column_stack([u, v, np.cross(u, v)]), (la / 2, lb / 2)


class Haze(InTheAir):
    """Mist over the whole scene: what is `half_at` metres from the camera is half hidden, twice as far three quarters. With
    `height` it lies on the ground at `floor` and thins above it, to a third at that height. Unless it has a `color` it has the
    scene's background, or the light at the horizon of a sky's picture behind it, so that things fade into the distance; it may follow a value, and `half_at` too."""

    def __init__(self, half_at=40, color=None, *, floor=None, height=None, opacity=None, unlit: bool = False, key: str | None = None):
        what = type(self).__name__
        half = _size(half_at, what, "half_at")
        if height is not None:
            height = fold(height)
            if is_expr(height) or not isinstance(height, float) or not math.isfinite(height) or height <= 0:
                _refuse(f"{what}(height={height!r}): how high over its floor it is a third as thick, a number of metres above 0")
        elif floor is not None:
            _refuse(f"{what}(floor={floor!r}) needs a height=, how fast it thins above that floor")
        node = Density(kind="haze", height=height, key=key, type_name=what)
        node.translation = (0., 0., 0. if floor is None else fold(floor))
        node.strength = math.log(2) / half  # half is gone where strength times distance is ln 2
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        super().__init__(node, color, unlit=unlit)

    @property
    def half_at(self):
        """How far from the camera things are half hidden, in metres: `haze.animate.set(half_at=10)` thickens it."""
        return math.log(2) / self._get_number("strength")

    @half_at.setter
    def half_at(self, value) -> None:
        self._set_number("strength", math.log(2) / _size(value, type(getattr(self, "_real", self)).__name__, "half_at"))

    def _has_own_points(self) -> bool:
        return False  # it is everywhere

    def _points(self) -> np.ndarray:
        return np.zeros((0, 3))


class Cloud(InTheAir):
    """A cloud. Its `kind` is "cumulus", the white heap of a fine day on its flat base; "congestus", a mountain of turrets; or
    "cumulonimbus", the storm's tower, which goes through a sheet of ice that `wind`, a direction, draws out beyond it. "fair",
    "towering" and "storm" mean the same three. `at` is the middle of its base, though `move_to` goes by its centre as on
    everything, and `width` how wide it is there, 6 unless it is stated; `height` is the kind's own unless it is stated, and the wind
    blows to the right. Another `seed` is another cloud of the same kind.

        sky = P.Group(*(P.Cloud("cumulus", at=(x, y, 900), width=900, seed=k) for k, (x, y) in enumerate(places)))
        storm = P.Cloud("cumulonimbus", at=(4000, 30000, 800), width=9000, wind=P.RIGHT)
        grows = P.Cloud("congestus", at=(0, 60, 6), width=20, age=0)
        s.play(grows.animate(run_time=8).set(age=1.4))

    A plume, a mushroom of smoke, a ring, whatever billows: a function builds a kind of your own out of puffs, balls of mist that melt
    into one body, which gets its heads, its edges and its light as the named ones do. Its lengths are the scene's; `width` makes it
    all so wide. It is given a `P.Puffs`, whose words say the rest:

        def plume(c):
            for k in range(40):
                c.puff((.004*k*k, c.lot(-.02, .02)*k, .12*k), .2 + .03*k, torn=k/50)
        s.add(P.Cloud(plume, at=chimney, color="#6b6660", wind=P.RIGHT))

    The puffs may be the rows of a table too, `P.Cloud(rows)`: `place` and `radius`, and any of `flat`, `heads`, `torn`, `thin` and
    `streaks` as `P.Puffs.puff` has them. So smoke is what the particles of a simulation carry, `P.Rows.from_samples(...)`, or what a
    function of the row and the time says. Of rows by a function `width` says about how wide it is, since nobody else can. Then the
    heads on it stand still while the puffs go through them, unless `came` says how far the wind has taken all of it by now, a vector:
    `came=lambda r: (2*P.time(), 0, 0)`. Of samples the engine sees it.

    The scene's sun, lamps, sky and fill light it, and it shades itself: let the sun come from one side, for the light draws it.
    Its size counts for nothing in how it looks, so one of 3 metres over a stage looks as one of 3
    kilometres. `color` is what a thick piece of it sends back of white light, white unless stated; `density=.3` makes thinner
    mist of it, that more light comes through, and 3 denser. `unlit=True` shows it flat, in its colour. It is moved, turned,
    scaled and faded as solids are, and `age` is how far its life has come: its puffs rise out of its base one after another,
    boil, and fray away. 0 is nothing yet, 1 full grown, as it is made, and 2 gone, so a sky seen in time lapse is clouds
    whose ages differ, all going on. Its shadow falls on solids and
    land where the lamp casts one, though not yet on another cloud."""

    def __init__(self, kind="cumulus", at=C.ORIGIN, width=None, height=None, color=WHITE, *, seed: int = 1, wind=None, density=1, age=1,
                 detail: float = .5, opacity=None, unlit: bool = False, key: str | None = None):
        what = type(self).__name__
        wide = None if width is None else _size(width, what, "width")
        if isinstance(seed, bool) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 2**32:
            _refuse(f"{what}(seed={seed!r}): a whole number of at least 0; each is another cloud")
        way = as_point(C.RIGHT if wind is None else wind, "wind")
        if is_live(*way) or not np.any(way.astype(float)[:2]):
            _refuse(f"{what}(wind={wind!r}): the level direction that the wind blows to, a number each, as P.RIGHT")
        if detail not in (1, .5, .25):
            _refuse(f"{what}(detail={detail!r}): 1, .5 or .25 of the picture's size")
        blows = math.atan2(float(way[1]), float(way[0]))
        if isinstance(kind, str):
            wide = 6 if wide is None else wide
            made = self._named(what, kind, wide, height, int(seed), blows)
        else:
            if height is not None:
                _refuse(f"{what}(height={height!r}): it is as high as its puffs make it; `width` makes all of it larger")
            made, wide = _built(what, kind, wide, width, int(seed), blows)
        table, look, box = made
        node = Density(kind="cloud", table=table, cloud=look, box=box, detail=detail, key=key, type_name=what)
        node.translation, node.scale = tuple(as_point(at, "at")), (wide, wide, wide)
        node.strength, node.age = _strength(density, what, "density"), _strength(age, what, "age")
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        super().__init__(node, color, unlit=unlit)

    @staticmethod
    def _named(what: str, said: str, wide, height, seed: int, blows: float) -> tuple:
        kind = next((k for k, (_, _, other, _) in KINDS.items() if said in (k, other)), None) or _refuse(
            f"{what}({said!r}): it is one of " + ", ".join(f"{k!r}, {says}" for k, (*_, says) in KINDS.items()) + ", or a function that builds one of puffs")
        if height is None:
            ratio = KINDS[kind][1]
        else:
            high = _size(height, what, "height")
            ratio = fold(high / wide)
            if is_expr(ratio):
                _refuse(f"{what}(height={height!r}): how high it is of its width can't follow a value: it would be another cloud at each instant. Scale it instead")
            if not .05 <= ratio <= 5:
                _refuse(f"{what}(width={wide!r}, height={height!r}): its height is from a twentieth of its width to 5 times that")
        way = math.cos(blows), math.sin(blows)
        c = named(kind, float(ratio), seed, way)
        reach = [(x, y, z) for x in (-.5, .5) for y in (-.5, .5) for z in (0.0, float(ratio))]
        if kind == "cumulonimbus":  # its sheet
            reach += [(x + 1.6 * way[0], y + 1.6 * way[1], z) for x, y, z in reach if z]
        return _table(c.columns()), _look(c, 1.0, blows, reach), None

    @property
    def density(self):
        """How many times as dense its mist is as its kind has it: `cloud.animate.set(density=.2)` thins it out."""
        return self._get_number("strength")

    @density.setter
    def density(self, value) -> None:
        self._set_number("strength", _strength(value, type(getattr(self, "_real", self)).__name__, "density"))

    @property
    def age(self):
        """How far its life has come: 0 nothing of it yet, 1 full grown, 2 gone. `cloud.animate.set(age=2)` lets it fray away."""
        return self._get_number("age")

    @age.setter
    def age(self, value) -> None:
        self._set_number("age", _strength(value, type(getattr(self, "_real", self)).__name__, "age"))

    def _points(self) -> np.ndarray:
        if not self.node.cloud.reach:
            raise TypeError(f"{self!r}: a function says where its puffs are, so it has no one place or size to go by; place it by `at`")
        return np.array(self.node.cloud.reach)


class Clouds(Group):
    """A sky of fair-weather clouds: few large ones and many small, in loose rows along the wind with blue between them, all with their base
    at one height. They hide `cover` of the sky for one who looks straight up. `at` is the middle of them, 1,000 metres above the ground
    unless it is stated; `width` how wide the largest is, and all else goes by that; and `reach` how far they stand from the middle,
    seven times as far unless stated; beyond it whole rows of them go on to the horizon. Another `seed` is another sky.

        s = P.Scene(sky="clear")
        s.add(P.Clouds())
        sky = P.Clouds(cover=.1, seed=4, wind=P.RIGHT)
        s.play(sky.animate(run_time=8, rate_func=P.linear).shift(P.RIGHT*300))

    It is a group: `sky[0]` is the largest of its clouds, each a `P.Cloud` that may be moved, coloured or taken out."""

    def __init__(self, cover: float = .2, at=(0, 0, 1000), width: float = 1500, reach: float | None = None, *, seed: int = 1, wind=None, color=WHITE,
                 detail: float = .5, opacity=None, unlit: bool = False):
        what = type(self).__name__
        for name, v, low, high in (("cover", cover, 0, .8), ("width", width, 0, math.inf), ("reach", 1 if reach is None else reach, 0, math.inf)):
            if isinstance(v, bool) or not isinstance(v, (int, float, np.number)) or not low < v <= high or not math.isfinite(v):
                _refuse(f"{what}({name}={v!r}): " + ("a share of the sky, from above 0 to .8" if name == "cover" else "a number above 0"))
        middle, wide, far = as_point(at, "at"), float(width), float(7 * width if reach is None else reach)
        way = as_point(C.RIGHT if wind is None else wind, "wind")
        if is_live(*way) or not np.any(way.astype(float)[:2]):
            _refuse(f"{what}(wind={wind!r}): the level direction that the wind blows to, a number each, as P.RIGHT")
        blows = math.atan2(float(way[1]), float(way[0]))
        made = []
        for x, y, w, shape, (high, turn, thin) in _sky_of(float(cover), far / wide, int(seed)):
            along, across = x * math.cos(blows) - y * math.sin(blows), x * math.sin(blows) + y * math.cos(blows)
            one = Cloud("cumulus", at=middle + np.array([along * wide, across * wide, 0]), width=w * wide, height=high * w * wide, color=color,
                        seed=seed * 101 + shape, wind=way, density=thin, detail=detail, opacity=opacity, unlit=unlit)
            one.rotate(turn, about_point=one.node.translation)
            made.append(one)
        # And beyond them, where one sees rows of clouds and no single one, whole rows: so the sky has clouds down to its rim.
        for x, y, long, shape, turn in _rim_of(float(cover), far / wide, int(seed)):
            one = Cloud(bank, at=middle + np.array([x * wide, y * wide, 0]), width=long * wide, color=color, seed=seed * 101 + 50 + shape, detail=detail, opacity=opacity, unlit=unlit)
            one.rotate(turn, about_point=one.node.translation)
            made.append(one)
        super().__init__(*made)


_MANY, _MOST = 240, 1350  # clouds of one sky: up to so many it is few large ones and many small, then all get larger; and all that it is made of


def _sky_of(cover: float, reach: float, seed: int) -> list[tuple]:
    """Where the clouds of a sky stand, in widths of the largest: along the wind and across it, how wide, which shape, and what goes with
    that: how high it is of its width, how it is turned, and how dense. What is of one shape is alike in all of these, large or small, so
    the engine works out its form and its light once."""
    lot = _Lot(seed * 16 + 9)
    sorts = [(.5, 1.0, 8), (.25, .55, 8), (0, .22, 6)]  # those wider than this: how dense, what is small lets more light through; and how many shapes
    shapes = [[(round(lot(.3, .5), 2), lot(-.5, .5), thin) for _ in range(many)] for _, thin, many in sorts]
    # How many there are of a width falls with its 1.8th power, and each hides about .47 of its square. Beside them bits, a few to each.
    least, sizes, need = .3, [], cover * math.pi * reach * reach
    # Where they get dense they hide each other, so it takes more of them; and where that would be very many, they are larger ones.
    need *= 1 + .8 * max(cover - .47, 0)
    mean = lambda low: (1 - low ** 1.2) / 1.2 * .8 / (low ** -.8 - 1)  # of the squares, of those from there to 1
    while .47 * _MANY * mean(least) < need and least < .8:
        least += .01
    whole = 1.25 * need / (.47 * mean(least)) + _rows_beyond(cover)
    if whole > _MOST:
        _refuse(f"Clouds: a cover of {cover:g} out to {reach:g} times the width of the largest takes about {round(whole)} clouds, and {_MOST} is the most. Make them wider, or let them end nearer; "
                "beyond that whole rows go on to the horizon by themselves")
    while need > 0:
        sizes.append(1.0 if not sizes else (least ** -.8 + lot(0, 1) * (1 - least ** -.8)) ** (-1 / .8))
        need -= .47 * sizes[-1] ** 2
    sizes += [lot(.1, .22) for _ in range(len(sizes) // 4)]
    sizes.sort(reverse=True)
    rows, sway, phase = lot(3.2, 4.2), lot(.6, 1.2), lot(0, 1)
    out: list[tuple] = []
    used = [0] * len(sorts)
    for w in sizes:
        best = None
        for _ in range(40):
            if w < .5 and out and lot(0, 1) < .45:  # a small one that belongs to a large one
                x0, y0, w0, *_ = out[int(lot(0, 1) ** 2 * len(out))]
                angle, d = lot(0, 2 * math.pi), (w + w0) * lot(.45, .8)
                x, y = x0 + math.cos(angle) * d, y0 + math.sin(angle) * d
            else:
                angle, d = lot(0, 2 * math.pi), reach * math.sqrt(lot(0, 1))
                x, y = math.cos(angle) * d, math.sin(angle) * d
            if x * x + y * y > reach * reach:
                continue
            room = min((math.hypot(x - a, (y - b) * 1.3) - .46 * (w + v) for a, b, v, *_ in out), default=1.0)
            row = .5 + .5 * math.cos(2 * math.pi * (y / rows + phase + sway * .3 * math.sin(x / (2.3 * rows) + 5 * phase)))
            here = min(room, 0) * 6 + row * lot(0, 1)
            if best is None or here > best[0]:
                best = here, x, y
            if room >= 0 and row > lot(-.5, 1):
                break
        if best is not None:
            sort = next(i for i, (least_, *_) in enumerate(sorts) if w >= least_)
            nth = used[sort] % len(shapes[sort])
            used[sort] += 1
            out.append((best[1], best[2], w, 10 * sort + nth, shapes[sort][nth]))
    return out


def _rows_beyond(cover: float) -> int:
    return int(150 * cover) + 6


def _rim_of(cover: float, reach: float, seed: int) -> list[tuple]:
    """Rows of clouds round such a sky, out to four times as far: where, how long, which shape and how turned."""
    lot, out = _Lot(seed * 16 + 11), []
    many, turns = _rows_beyond(cover), [lot(0, math.pi) for _ in range(6)]
    for k in range(many):
        angle, far = 2.39996 * k + lot(-.4, .4), reach * (1.12 + 2.9 * ((k + lot(0, 1)) / many) ** 1.3)
        out.append((math.cos(angle) * far, math.sin(angle) * far, lot(5, 8), k % 6, turns[k % 6]))
    return out


def _table(columns: dict) -> Table:
    out = Table(len(columns["place"]), type_name="Puffs")
    for name, values in columns.items():
        out.constant(name, values, "place" if name == "place" else "number")
    return out


def _look(c: Puffs, wide: float, blows: float, reach) -> CloudLook:
    """What a cloud is like, of whose units so many are its width."""
    for name, most in (("heads", 1), ("edge", 100), ("ragged", 1), ("thick", 1e9)):
        v = getattr(c, name)
        if isinstance(v, bool) or not isinstance(v, (int, float, np.number)) or not 0 <= v <= most:
            _refuse(f"Cloud: its function set {name}={v!r}, and that is a number from 0 to {most:g}")
    heads = c.heads * wide
    return CloudLook(heads=heads, edge=c.edge * heads, thick=c.thick / wide, ragged=c.ragged, base=bool(c.base), wind=blows, seed=c.seed,
                     reach=tuple(tuple(map(float, p)) for p in reach))


def _built(what: str, kind, wide, width, seed: int, blows: float) -> tuple:
    """A cloud that a function builds of puffs, or that is a table's rows: its table, its look and where it ever is; and its scale."""
    c, rows = Puffs(seed, (math.cos(blows), math.sin(blows))), kind
    if not isinstance(kind, Rows):
        if not callable(kind):
            raise TypeError(f"{what}({kind!r}): the name of a kind, a function that builds one, def plume(c): c.puff(...), or P.Rows(place=..., radius=...)")
        rows = kind(c)
        if isinstance(rows, Rows) and c._rows:
            _refuse(f"{what}: its function placed puffs and gave rows; one of the two")
    corners = [(x, y, z) for x in (0, 1) for y in (0, 1) for z in (0, 1)]
    if not isinstance(rows, Rows):
        if not c._rows:
            _refuse(f"{what}: its function placed no puffs. It is given what places them: def plume(c): c.puff((0, 0, 1), .5)")
        columns = c.columns()
        if not (np.isfinite(np.concatenate([v.reshape(-1) for v in columns.values()])).all() and (columns["radius"] > 0).all()):
            _refuse(f"{what}: its function placed a puff whose numbers are not finite, or whose radius is not above 0")
        low, high = c.box()
        size = high - low
        return (_table(columns), _look(c, float(max(size[0], size[1])), blows, [low + size * k for k in corners]), None), 1 if wide is None else wide / float(size[0])
    for name, k in CloudLook.COLUMNS.items():
        if name in rows.columns():
            is_a, has = rows._column(name)
            if (is_a, has) != ("place" if name == "place" else "number", k):
                _refuse(f"{what}: the rows' {name!r} is {'a point a row' if name == 'place' else 'one number a row' if k == 1 else f'{k} numbers a row'}, and here a {is_a} of {has} numbers")
    if missing := [name for name in ("place", "radius") if name not in rows.columns()]:
        _refuse(f"{what}: the rows have no {missing[0]!r}; each is a ball of mist, by its place and its radius. They have {', '.join(rows.columns())}")
    held = _extent(rows)
    if held is None:
        if wide is None or is_expr(wide):
            _refuse(f"{what}: a function says where its puffs are, so say about how wide it is, width=, a number; its heads and its thickness go by that")
        return (rows.table, _look(c, float(wide), blows, ()), None), 1
    if wide is not None:
        _refuse(f"{what}(width={width!r}): its rows say how wide it is. Scale it instead")
    low, high, tall = held
    size = high - low
    look = _look(c, float(max(size[0], size[1])), blows, [low + size * k for k in corners])
    grows = any(name in rows.columns() for name in ("life", "rises", "spreads"))  # then the engine finds what it is in, as of what stands
    past = look.heads * (1 + .25 * np.array([1, 1, tall]))  # heads, and by how much a ball is larger for them (scene/description.h, Cloud::reach)
    return (rows.table, look, None if rows.table.samples == () or grows else (tuple(low - past), tuple(high + past))), 1


def _extent(rows: Rows) -> tuple | None:
    """Where the rows' balls ever are at the age 1, between the samples too, and how high for its width the highest of them is;
    None where a formula says it."""
    table, columns = rows.table, {c.name: c for c in rows.table.columns}
    if any(columns[name].formula is not None for name in ("place", "radius", "flat") if name in columns):
        return None
    rate, lows, highs, widest, tall = columns["place"].rate, [], [], 0., 1.
    last, was_there = np.zeros((table.rows, 8)), np.zeros(table.rows, bool)  # what each row was at the sample before
    for s in table.samples or (None,):
        there = slice(None) if s is None or s.rows is None else s.rows

        def held(name: str) -> np.ndarray:  # samples by rows by numbers, of the rows that are there
            c = columns[name]
            if c.values is None:
                return np.asarray(s.values[name], float).reshape(s.count, -1, c.width)
            return np.asarray(c.values[there], float)[None]

        # A ball's place, how far its speed takes it in a third of a step, its radius, and its height for its width.
        place, radius = held("place"), np.maximum(held("radius"), 0)
        on = held(rate) * (table.step / FLICKS_PER_SECOND / 3) if rate else np.zeros((1, 1, 3))
        flat = np.clip(held("flat"), .01, 100) if "flat" in columns else np.ones((1, 1, 1))
        many = (max(1 if s is None else s.count, 1), radius.shape[1])
        now = np.concatenate([np.broadcast_to(v, (*many, v.shape[2])) for v in (place, on, radius, flat)], 2)
        if now.size:
            # From one sample to the next it is no wider and no higher for its width than at one of the two, and between their places;
            # with speeds, within the four points of the curve (Bezier) that has those.
            was = np.concatenate([np.where(was_there[there, None], last[there], now[0])[None], now[:-1]])
            most = np.maximum(was, now)[..., 6:]
            reach = most[..., [0, 0, 0]] * np.concatenate([np.ones((*many, 2)), most[..., 1:]], 2)
            points = [was[..., :3], now[..., :3], was[..., :3] + was[..., 3:6], now[..., :3] - now[..., 3:6]]
            lows.append((np.min(points, 0) - reach).min((0, 1))), highs.append((np.max(points, 0) + reach).max((0, 1)))
            widest, tall = max(widest, now[..., 6].max()), max(tall, now[..., 7].max())
        was_there = np.zeros_like(was_there)
        if now.size:
            last[there], was_there[there] = now[-1], True
    low, high = (np.min(lows, 0), np.max(highs, 0)) if lows else (np.zeros(3), np.zeros(3))
    if not (widest > 0 and np.isfinite([low, high]).all()):
        _refuse("Cloud: no row that is ever there has a radius above 0, or a place is not finite")
    return low, high, tall


# -- the glow of a solid (`P.Glow`, mobject/effects.py) --------------------------------------------------------------------
# It is a halo stretched over the solid's own box and further, a child of the solid's node: so it moves, turns, fades and comes
# and goes with it. Its light is as bright at the solid's outline as its strength says, not in the middle, which the solid
# hides. What glows sends out light itself: some of its own colour, and white as far as the glow makes it white.
_CORE = .15
_REACH = 1.5  # how much further than the glow's size its last, faint light lies
_RIM = .5     # the light at the outline, of the glow's colour
_OWN = .5     # the light of the solid, of its own colour
_HOT = (4.0, 1.0)  # that of one its glow turns all white, of its own colour and white: the look bends it to a pale, hot tone


def _box(h) -> tuple:
    p = h._points()
    low, high = p.min(0), p.max(0)
    return tuple(float(v) for v in (low + high) / 2), tuple(float(v) for v in (high - low) / 2)


def half_sizes(h) -> tuple:
    """Half its box along its own three axes, in units of the scene where its size is a number."""
    size = [h.node.base("scale")[k] for k in range(3)]
    return tuple(v * (1.0 if is_live(s) else abs(float(s))) for v, s in zip(_box(h)[1], size))


def wide(h) -> float:
    """How wide a solid's glow is by itself: as the solid is; of a rod as it is across, and wide enough to be seen along it."""
    _, across, along = sorted(half_sizes(h))
    return max(2 * across, .3 * along)


def refuse_glow(h) -> None:
    from .curve import Curve3D

    if h._is_line():
        raise NotImplementedError(f"{h!r} has no glow of its own: give it light, emission=P.YELLOW with emission_strength=4, and what is "
                                  "above 1 blooms, where the frame has a bloom; or lay a P.Halo(center, radius) where it should shine")
    if isinstance(h, Curve3D):
        raise NotImplementedError(f"{h!r} has no glow yet, which would follow it along its length: lay a P.Halo(center, radius) where "
                                  "it should shine")
    h._points()  # what changes shape says so


def glow_of(source, spec, share: int, fixed: tuple):
    from palladion.mobject.effects import _WHITE, Cast, _values

    lengths = Tracker(label="glow")
    lengths.casts = "glow"
    if share == _WHITE:
        source.add(lengths)
        return Cast("glow", (), lengths, None, share, fixed)
    halo = Density(kind="halo", core=_CORE, type_name="Glow")
    halo.casts = "glow"
    source.add(halo, lengths)
    cast = Cast("glow", (halo,), lengths, None, share, fixed)
    for n, prop, v in _values(cast, spec):
        setattr(n, prop, (v[0], 0.0) if n is lengths else v)
    return cast


def _through(rho):
    """What a line of sight that passes a halo's middle at `rho` of its radius gets of its light, times a constant."""
    h, p = X.sqrt(1 - rho * rho), X.sqrt(rho * rho + _CORE * _CORE)
    w = 1 / (1 + _CORE * _CORE)
    return X.arctan2(h, p) / p - w * (h + w * (h * h * h * (2 / 3) + w * h * h * h * h * h * (8 / 15)))


def _own_colour(src) -> tuple | None:
    """The one colour of a solid; None where a picture, a palette or a shader gives it many."""
    from .images import worn

    return None if src.shader is not None or src.color_by is not None or worn(src, "color") is not None else tuple(src.read("base_color", k) for k in range(3))


def tie_glow(h, casts) -> None:
    """Writes how the glow of `h` follows from its numbers and from the solid."""
    from .emission import own as own_light, with_glow
    from .images import shines_by_image

    src, (middle, half) = h.node, _box(h)
    size = [X.maximum(abs(src.read("scale", k)), .01) for k in range(3)]
    own, light = _own_colour(src), list(own_light(src))  # a lamp sends out light as it is
    for cast in casts:
        if not cast.draws:
            white = X.minimum(X.maximum(cast.lengths.read("value", 1), 0.0), 1.0)
            light = [v + white * (_HOT[0] * c + _HOT[1]) for v, c in zip(light, own or (0.0, 0.0, 0.0), strict=True)]
            continue
        halo, reach, strength = cast.draws[0], cast.lengths.read("value", 0) * _REACH, X.maximum(cast.lengths.read("value", 1), 0.0)
        halo.translation = middle
        halo.scale = tuple(v + reach / s for v, s in zip(half, size))
        k = sorted(range(3), key=lambda k: half[k])[1]  # its outline: of a stick across it, of a plate along it
        halo.strength = strength * _RIM * _through(0.0) / _through(X.minimum(half[k] * size[k] / (half[k] * size[k] + reach), .95))
        if own is not None:
            light = [v + X.minimum(strength, 2.0) * _OWN * c for v, c in zip(light, own)]
        if not cast.fixed[0]:  # of no colour of its own
            halo.base_color = tuple(src.read("base_color", k) for k in range(3))
    if (src.shader is None or src.shader.matter) and not shines_by_image(src):  # what a Matter leaves unsaid is the body's
        with_glow(src, light)
