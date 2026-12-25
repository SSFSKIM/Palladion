"""Light and mist in the air of a 3D scene (C12): a halo round a lamp, a haze over everything, fog that lies low, a cloud.

Light has a `strength` and adds to what is seen through it; mist has an `opacity` and covers what is seen through it, in its
own colour. Neither has a surface: solids, glass and signs stand in them, before them and behind them, and they may be moved,
sized, coloured and faded as solids are. They throw no shadow, and no mirror shows them yet."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Density, Tracker
from palladion.ir import schema_fb as fb
from palladion.mobject.frame import Hull, is_live, map_points, matrix_quaternion, mul, numbers
from palladion.mobject.values import as_point, fold, is_expr
from palladion.theme import constants as C
from palladion.theme.colors import WHITE
from palladion.theme.colors import color as _color

from . import shapes
from .coloring import SpaceHandle
from .solids import _between, _refuse, _size

_LAMP = 0.08  # the radius of a halo's bright middle, of its own


_SAYS = {"strength": "2 for twice as bright", "density": "3 for three times as dense", "age": "2 for gone; 0 is nothing of it yet"}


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
        node.translation, node.scale = tuple(as_point(center, "center")), (r, r, r)
        node.strength = _strength(strength, what)
        if opacity is not None:
            node.opacity = opacity
        super().__init__(node, color, unlit=unlit)

    def _points(self) -> np.ndarray:
        return shapes.sphere(16).mesh[0].reshape(-1, 3)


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
    everything, and `width` how wide it is there; `height` is the kind's own unless it is stated, and the wind blows to the right. Another `seed` is another cloud of the same kind.

        sky = P.Group(*(P.Cloud("cumulus", at=(x, y, 900), width=900, seed=k) for k, (x, y) in enumerate(places)))
        storm = P.Cloud("cumulonimbus", at=(4000, 30000, 800), width=9000, wind=P.RIGHT)
        grows = P.Cloud("congestus", at=(0, 60, 6), width=20, age=0)
        s.play(grows.animate(run_time=8).set(age=1.4))

    The scene's sun, lamps, sky and fill light it, and it shades itself: let the sun come from one side, for the light draws it.
    Its size counts for nothing in how it looks, so one of 3 metres over a stage looks as one of 3
    kilometres. `color` is what a thick piece of it sends back of white light, white unless stated; `density=.3` makes thinner
    mist of it, that more light comes through, and 3 denser. `unlit=True` shows it flat, in its colour. It is moved, turned,
    scaled and faded as solids are, and `age` is how far its life has come: its turrets rise out of its base one after another,
    boil, and fray away. 0 is nothing yet, 1 full grown, as it is made, and 2 gone, so a sky seen in time lapse is clouds
    whose ages differ, all going on. It throws no shadow on other things yet."""

    _KINDS = {"cumulus": (.45, "fair", "the heap of a fine day"), "congestus": (1.0, "towering", "a mountain of turrets"),
              "cumulonimbus": (1.0, "storm", "the storm's tower through its sheet of ice")}  # its height of its width; its other name

    def __init__(self, kind: str = "cumulus", at=C.ORIGIN, width=6, height=None, color=WHITE, *, seed: int = 1, wind=None, density=1, age=1,
                 detail: float = .5, opacity=None, unlit: bool = False, key: str | None = None):
        what = type(self).__name__
        kind = next((k for k, (_, other, _) in self._KINDS.items() if kind in (k, other)), None) or _refuse(
            f"{what}({kind!r}): it is one of " + ", ".join(f"{k!r}, {says}" for k, (_, _, says) in self._KINDS.items()))
        wide = _size(width, what, "width")
        if height is None:
            ratio = self._KINDS[kind][0]
        else:
            high = _size(height, what, "height")
            ratio = fold(high / wide)
            if is_expr(ratio):
                _refuse(f"{what}(height={height!r}): how high it is of its width can't follow a value: it would be another cloud at each instant. Scale it instead")
            if not .05 <= ratio <= 20:
                _refuse(f"{what}(width={width!r}, height={height!r}): its height is from a twentieth of its width to 20 times that")
        if isinstance(seed, bool) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 2**32:
            _refuse(f"{what}(seed={seed!r}): a whole number of at least 0; each is another cloud")
        way = as_point(C.RIGHT if wind is None else wind, "wind")
        if is_live(*way) or not np.any(way.astype(float)[:2]):
            _refuse(f"{what}(wind={wind!r}): the level direction that the wind blows to, a number each, as P.RIGHT")
        if detail not in (1, .5, .25):
            _refuse(f"{what}(detail={detail!r}): 1, .5 or .25 of the picture's size")
        node = Density(kind="cloud", cloud={"kind": kind, "height": float(ratio), "seed": int(seed), "wind": math.atan2(float(way[1]), float(way[0]))},
                       detail=detail, key=key, type_name=what)
        node.translation, node.scale = tuple(as_point(at, "at")), (wide, wide, wide)
        node.strength, node.age = _strength(density, what, "density"), _strength(age, what, "age")
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        super().__init__(node, color, unlit=unlit)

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
        words = self.node.cloud
        points = np.array([(x, y, z) for x in (-.5, .5) for y in (-.5, .5) for z in (0., words["height"])])
        if words["kind"] == "cumulonimbus":  # its sheet
            way = np.array([math.cos(words["wind"]), math.sin(words["wind"]), 0.])
            points = np.concatenate([points, way * 1.6 + points[points[:, 2] > 0]])
        return points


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


def refuse_glow(h) -> None:
    from .curve import Curve3D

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
    from .images import shines_by_image

    src, (middle, half) = h.node, _box(h)
    size = [X.maximum(abs(src.read("scale", k)), .01) for k in range(3)]
    before = src.__dict__.setdefault("_unglowing", src.base("emission"))  # a model's lamp sends out light as it is
    own, light = _own_colour(src), list(before)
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
    if src.shader is None and not shines_by_image(src):
        src.emission = tuple(light)
