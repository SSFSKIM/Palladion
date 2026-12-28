"""Smoke, steam and dust, which the air carries: `P.Smoke`.

It is stuff that the engine works out, moment after moment, from where it comes out, how fast and how hot, and from the winds: it
rolls, thins and drifts apart by itself. Metres, kelvin and seconds."""

from __future__ import annotations

import math
import warnings
from dataclasses import dataclass, replace

import numpy as np

from palladion.core import Density, Node, bakes, invocation
from palladion.mobject.frame import is_live
from palladion.mobject.handle import Mobject
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold, is_expr

from .air import InTheAir, _share, _strength
from .cloth import _nodes
from .solids import _refuse


@dataclass(frozen=True)
class _Kind:
    """What a smoke is like, whatever its size: `r` is the radius of what it comes out of, and `sqrt(r / g)` the time in which that rolls."""

    color: str      # what a thick piece of it sends back of white light
    heat: float     # K above the air
    dark: float     # optical depths across r, where it comes out
    heavy: float = 0.0  # by how much a unit of it makes the air heavier, a share of that
    dries: float = 0.0  # units that go in each such time
    cools: float = 0.8  # what a second leaves of its heat
    unrest: float = 0.25  # how much of its speed comes and goes
    patches: float = 0.0  # how much of the mouth gives nothing for a while
    grows: float = 0.0  # by which power of its size it is thicker: vapour is as dense off a cup as out of a stack, and lies across it that much less deep


KINDS = {
    "wood": _Kind("#b9b7b4", 70, 2.75, patches=.5), "steam": _Kind("#ffffff", 75, 2.2, dries=.03, patches=.85, grows=.5), "oil": _Kind("#1d1b1a", 900, 6, cools=.55, patches=.35),
    "dust": _Kind("#c3aa86", 0, 2, heavy=.12, unrest=.6, patches=.5), "incense": _Kind("#c9ced6", 160, 1.3, unrest=.04),
}
_FINE, _DRAFT = 16, 5  # cells in r
_LEAST = .0012  # metres: the air's own thickness lets nothing smaller live long
_THICK = .27  # half the height of a mouth, of its radius
_WAY, _MOST = 25, 8.0  # what it has gone when it is first seen, of r, and seconds at the most


class Smoke(InTheAir):
    """Smoke, which rises, rolls and drifts by itself: `P.Smoke((0, 0, 3.2), radius=.5, kind="wood")` comes out of a round mouth there,
    `P.Smoke(cup, kind="steam")` off the skin of an object, seen or hidden. A P.Wind in the scene takes it along.

    `kind` is "wood", grey; "steam", white, which dries up at its rims; "oil", black and very hot; "dust", which is heavy and sinks; or
    "incense", a thin thread. Any size is said by `radius` alone: a cup's or a volcano's rolls as it should.

    `speed` is how fast it comes out, metres a second: a number, upward out of a mouth and outward off an object, or three, along x, y, z;
    `heat` how much hotter than the air it is, kelvin, by which it rises; both as such smoke has them where they are left out. `amount` is
    how much comes out, 1 as the kind has it. These three change as the scene plays, and what is in the air already goes on:
    `scene.play(smoke.animate.set(amount=0))` stops it. `density` is how thick all of it is drawn, and it is coloured and faded as a
    cloud is: none of that works it out anew.

    `lasts` is after how many seconds half of it is gone; left out, only what makes it thin does that. `touches` is what it goes round, one
    or a list: solids, meshes and groups of them, moving or not. Nothing else stops it: a floor that isn't named lets it through.

    It lies in the scene's air: in a group, or following a place that moves, only the mouth goes along, `P.Smoke(ship.point_at((0, 0, 3)))`.

    `settle` is how many seconds it has been coming out when it is first seen; left out, as long as it takes to stand there, 8 at the most, and with 0
    it begins then. `finest` is how small the smallest is that it shows, metres; left out, a sixteenth of the radius, or a millimetre. Half of that is about ten
    times as much to work out. `detail` is at what share of the picture's size it is drawn, 1, .5 or .25."""

    def __init__(self, place=(0, 0, 0), *, radius=None, speed=None, kind: str = "wood", heat=None, density=1, amount=1, lasts: float | None = None,
                 finest: float | None = None, touches=None, settle: float | None = None, color=None, opacity=None, detail: float = .5, key: str | None = None):
        bakes.made = True
        what = type(self).__name__
        if kind not in KINDS:
            _refuse(f"P.{what}(kind={kind!r}): there are {', '.join(KINDS)}")
        k = KINDS[kind]
        for name, v in (("lasts", lasts), ("finest", finest), ("radius", radius)):
            if v is not None and (is_expr(v) or isinstance(v, bool) or not (math.isfinite(v) and v > 0)):
                _refuse(f"P.{what}({name}={v!r}): {'seconds' if name == 'lasts' else 'metres'}, a number above 0")
        if settle is not None and (is_expr(settle) or not (math.isfinite(settle) and settle >= 0)):
            _refuse(f"P.{what}(settle={settle!r}): seconds, a number not below 0")
        if detail not in (1, .5, .25):
            _refuse(f"P.{what}(detail={detail!r}): 1, .5 or .25 of the picture's size")
        touched = _nodes(touches) or ()
        if not all(isinstance(t, Node) for t in touched):
            _refuse(f"P.{what}(touches={touches!r}): solids and meshes of the scene, one or a list")

        skin = isinstance(place, (Mobject, Node))
        r = float(radius) if radius is not None else _radius(what, place) if skin else .5
        hot = fold(k.heat if heat is None else heat)
        if speed is None:  # hot: by what it is lighter; cold: as something that is let fall
            light = max(k.heat if is_expr(hot) else hot, 0) / 300
            speed = 1.2 * math.sqrt(9.81 * r * light / (1 + light / 3)) if light else .7 * math.sqrt(9.81 * r)
            speed = .4 * speed if skin else speed
        vent = bakes.Vent(size=(r, _THICK * r, 1), unrest=k.unrest, patches=k.patches, of=tuple(_nodes(place)) if skin else None, type_name="Vent")
        smoke = bakes.Smoke(cell=max(r / (_DRAFT if invocation.draft() else _FINE), _LEAST) if finest is None else float(finest), dark=k.dark * min((r / .5) ** k.grows, 1) / r, heavy=k.heavy, lasts=float(lasts or 0),
                            dries=k.dries * math.sqrt(9.81 / r), cools=k.cools, touches=tuple(touched), draft=invocation.draft() and finest is None)
        node = Density(vent, kind="smoke", smoke=smoke, detail=detail, key=key, type_name=what)
        if not skin:
            node.translation = tuple(as_point(place, "place"))
        node.strength = _strength(density, what, "density")
        if opacity is not None:
            node.opacity = _share(opacity, what, "opacity")
        super().__init__(node, k.color if color is None else color)
        warnings.warn(f"P.{what}: it is worked out, but no frame shows it yet; P.Cloud with a function that places its puffs draws smoke today", stacklevel=2)
        self._skin, self._across = skin, r
        # Public names: `.animate` gives a chain its own views of what stands in one.
        self.sends, self.warmth = ValueTracker(0), ValueTracker(0)
        self.blows = tuple(ValueTracker(0) for _ in range(4))  # along x, y and z of the mouth, and outward
        self.amount, self.heat, self.speed = amount, hot, speed
        vent.strength, vent.heat = self.sends.value, self.warmth.value
        vent.velocity, vent.outward = tuple(t.value for t in self.blows[:3]), self.blows[3].value
        if settle is None:
            fast = [t.base for t in self.blows]
            fast = 0. if any(map(is_expr, fast)) else math.sqrt(sum(v * v for v in fast))
            settle = min(_MOST, _WAY * r / fast) if fast else _MOST
        node.smoke = replace(smoke, settle=float(settle))

    def _taken_with(self) -> list:
        return [*super()._taken_with(), self.sends, self.warmth, *self.blows]

    @property
    def density(self):
        """How many times as thick it is drawn as its kind has it: `smoke.animate.set(density=.2)` thins it out."""
        return self._get_number("strength")

    @density.setter
    def density(self, value) -> None:
        self._set_number("strength", _strength(value, "Smoke", "density"))

    @property
    def amount(self):
        """How much of it comes out: 1 as its kind has it, 0 none."""
        return self.sends.get_value()

    @amount.setter
    def amount(self, value) -> None:
        self.sends.set_value(_strength(value, "Smoke", "amount"))

    @property
    def heat(self):
        """How much hotter than the air it comes out, kelvin."""
        return self.warmth.get_value()

    @heat.setter
    def heat(self, value) -> None:
        v = fold(value)
        if not is_expr(v) and not (math.isfinite(v) and v > -250):
            _refuse(f"Smoke(heat={value!r}): kelvin above the air, a number above -250")
        self.warmth.set_value(v)

    @property
    def speed(self):
        """How fast it comes out, metres a second: upward, or outward off an object; three numbers where it goes sideways too."""
        x, y, z, out = self.blows
        if self._skin and not any(is_expr(t.base) or t.base for t in (x, y, z)):
            return out.get_value()
        return tuple(t.get_value() for t in (x, y, z)) if any(is_expr(t.base) or t.base for t in (x, y)) else z.get_value()

    @speed.setter
    def speed(self, value) -> None:
        if isinstance(value, (tuple, list, np.ndarray)):
            v = (*(fold(x) for x in as_point(value, "speed")), 0.)
        else:
            v = fold(value)
            v = (0., 0., 0., v) if self._skin else (0., 0., v, 0.)
        if any(not is_expr(x) and not math.isfinite(x) for x in v):
            _refuse(f"Smoke(speed={value!r}): metres a second, a number, or three along x, y, z")
        for t, x in zip(self.blows, v, strict=True):
            t.set_value(x)

    def _has_own_points(self) -> bool:
        return not self._skin  # else it is where that is

    def _points(self) -> np.ndarray:
        r, h = self._across, _THICK * self._across
        return np.zeros((0, 3)) if self._skin else np.array([(x, y, z) for x in (-r, r) for y in (-r, r) for z in (-h, h)])


def _radius(what: str, thing) -> float:
    """Half of what is neither the longest nor the shortest side of an object."""
    if isinstance(thing, Mobject):
        sides = [fold(v) for v in (thing.width, thing.depth, thing.height)]
        if not is_live(*sides):
            if (r := sorted(map(float, sides))[1] / 2) > 0:
                return r
            _refuse(f"P.{what}({thing!r}): it has no size")
    _refuse(f"P.{what}({thing!r}): how large that is follows a value, so say how large the smoke's heaps are, radius=, in metres")
