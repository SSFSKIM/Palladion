"""Where a liquid comes out: `P.Tap`."""

from __future__ import annotations

import math

import numpy as np

from palladion.theme import constants as C
from palladion.core import Group as GroupNode
from palladion.core import bakes
from palladion.mobject.frame import Hull
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold, is_expr

from .coloring import SpaceHandle
from .solids import _direction, _refuse


class Tap(SpaceHandle):
    """The round mouth of a tap, a hose, a spring, a wound, out of which a `P.Liquid` comes: `P.Liquid(P.Tap((0, 0, .4)), "water", touches=basin)`. It isn't
    seen: draw what it is the mouth of, and leave that out of `touches`, or put the mouth just outside of it. Metres and seconds.

    `radius` is the mouth's, `direction` where it sends the liquid, `speed` how fast: a tap's gives 1, a garden hose 5, a fountain's 8. `spread` is how fast it
    goes outwards at the mouth's rim, metres a second, for a shower or a spray, and `unrest` how much its way sways, a share of its speed.

    `open` is how much of its mouth it fills, from 0, shut, to 1; it and `speed` and `spread` change as the scene plays: `scene.play(tap.animate.set(open=0))`.
    The tap is moved and turned as any thing is, alone or in a group: a hose that swings, a jug's spout, a cloud that rains."""

    _HULL = Hull(((0., 0., 1.),))

    def __init__(self, at=C.ORIGIN, *, radius: float = .006, speed=1, direction=C.IN, spread=0, open=1, unrest: float = .05, key: str | None = None):  # noqa: A002
        for name, v, zero in (("radius", radius, False), ("unrest", unrest, True)):
            if is_expr(v) or isinstance(v, bool) or not (math.isfinite(v) and (v >= 0 if zero else v > 0)):
                _refuse(f"P.Tap({name}={v!r}): {'metres, a number above 0' if name == 'radius' else 'a share of its speed, from 0 up'}")
        self._vent = vent = bakes.Vent(size=(float(radius), float(radius), 1), unrest=unrest, type_name="Vent")
        node = GroupNode(vent, key=key, type_name="Tap")
        node.translation, node.rotation = tuple(as_point(at, "at")), _direction(direction, "P.Tap")
        super().__init__(node)
        self._radius = float(radius)
        self.runs, self.widens, self.fills = ValueTracker(0), ValueTracker(0), ValueTracker(0)  # public: `.animate` gives a chain its own views of these
        self.speed, self.spread, self.open = speed, spread, open
        vent.velocity, vent.outward, vent.strength = (0, 0, self.runs.value), self.widens.value, self.fills.value

    def _taken_with(self) -> list:
        return [*super()._taken_with(), self.runs, self.widens, self.fills]

    def _points(self) -> np.ndarray:
        r = self._radius
        return np.array([(x, y, 0.) for x in (-r, r) for y in (-r, r)])

    @property
    def speed(self):
        """How fast the liquid comes out, metres a second."""
        return self.runs.get_value()

    @speed.setter
    def speed(self, value) -> None:
        self.runs.set_value(_number(value, "speed"))

    @property
    def spread(self):
        """How fast it goes outwards at the mouth's rim, metres a second."""
        return self.widens.get_value()

    @spread.setter
    def spread(self, value) -> None:
        self.widens.set_value(_number(value, "spread"))

    @property
    def open(self):
        """How much of its mouth the liquid fills: 0 shut, 1 all of it."""
        return self.fills.get_value()

    @open.setter
    def open(self, value) -> None:
        self.fills.set_value(_number(value, "open", 1))


def _number(value, name: str, most: float = math.inf):
    v = fold(value)
    if not is_expr(v) and not (math.isfinite(v) and 0 <= v <= most):
        _refuse(f"Tap({name}={value!r}): {'from 0 to 1' if most == 1 else 'metres a second, a number not below 0'}")
    return v
