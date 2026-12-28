"""Words that stand beside a thing of the 3D scene and face whoever looks: the names and numbers of `ThreeDAxes` (C5).

They are 2D objects, placed in the frame by where the camera sees their point at each moment. The camera is the scene's,
which an object does not know as it is made: until the scene is handed over it goes by a camera of its own, an `Eye`,
which stands where a scene's own camera does, and which then takes the scene's."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.mobject import world
from palladion.mobject.collection import VGroup
from palladion.mobject.frame import add, mul
from palladion.mobject.values import fold, is_expr, point

from .camera import Camera, _at_start

_SHORT = 0.1  # of the frame: a direction seen shorter than this counts less and less


class Eye:
    """Who looks. `takes(camera)` makes it the scene's camera, from then on."""

    def __init__(self):
        self.camera = Camera()
        self._saw = []  # the points it was asked for, each with where it was, for a camera that is rolled

    def takes(self, camera: Camera | None) -> None:
        """`camera`, or without one the view of a scene that states none."""
        mine, new, camera = self.camera, camera is None, camera or Camera()
        rolled = camera._rolled()
        for own, its in ((*zip(mine._target, camera._target, strict=True),
                          *((own, camera._values[n]) for n, own in mine._values.items() if n != "roll"))):
            own.node.value = (its.base if new else its.value), 0.0
        if is_expr(rolled) or rolled:
            mine._of_roll().node.value = rolled, 0.0
            for p, seen in self._saw:
                world.note_sight(camera._scene, seen, lambda p=p: mine._in_frame(p)[:2], rolled=None)
            self._saw = []

    def sees(self, p) -> tuple:
        """Where a point of the scene is in the frame, and how large a unit is there."""
        got = self.camera._in_frame(p)
        self._saw.append((p, got[:2]))
        return got


def seen_way(eye: Eye, a, b) -> tuple:
    """The way from `a` to `b` as it is seen, of length 1; shorter where they are seen nearly at one place."""
    ax, ay, _ = eye.sees(a)
    bx, by, _ = eye.sees(b)
    x, y = add(bx, mul(-1.0, ax)), add(by, mul(-1.0, ay))
    size = X.sqrt(x * x + y * y + _SHORT**2)
    return x / size, y / size


def beside(words, eye: Eye, at, way, buff: float, reach=0.0) -> None:
    """Keeps `words` beside the point `at` of the scene, their nearest edge `buff` from it along `way` (a direction of the
    frame) and `reach` more, in units of the scene there."""
    x, y, unit = eye.sees(at)
    wide, high = float(words.width) / 2, float(words.length_over_dim(1)) / 2
    # As far as its box is deep that way: none of it is nearer than the edge that a line across `way` touches.
    out = add(add(add(mul(wide, abs(way[0])), mul(high, abs(way[1]))), buff), mul(reach, unit))
    words.always.move_to(point([add(x, mul(way[0], out)), add(y, mul(way[1], out)), 0.0]))


class Facing(VGroup):
    """Words that face the camera, as a group of their own."""

    _eye = None

    def _seen_by(self, camera) -> None:
        self._eye.takes(camera)


def starts(values) -> list[float] | None:
    """The values as numbers as the scene starts, or None where one is known only as it plays (where an object is)."""
    from palladion.core.lighting import _Unknown

    try:
        return [_at_start(v) if is_expr(fold(v)) else float(fold(v)) for v in values]
    except (_Unknown, TypeError, ValueError):
        return None


def turned_side(way, toward) -> float:
    """1 where the left of `way` (numbers) looks towards `toward`, -1 where the right does; the left where neither."""
    side = -way[1] * toward[0] + way[0] * toward[1]
    if abs(side) < 1e-6 * math.hypot(*way):
        side = way[1]  # the side at the left of the picture
    return 1.0 if side >= 0 else -1.0


__all__ = ["Eye", "Facing", "beside", "seen_way", "starts", "turned_side"]
