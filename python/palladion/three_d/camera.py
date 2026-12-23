"""`Camera3D`: where a 3D scene is seen from, as an author thinks of it (C5).

It looks at a point, from a distance, at two angles, and each of these is a value of its own that a script sets,
animates or lets follow another. The camera's place and turn are expressions of them, so a move from one view to
another goes round what it looks at and never through it."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Camera
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold, is_expr, point
from palladion.theme import constants as C
from palladion.theme.default import current_theme
from palladion.timeline.animation import Animation, Change

from .placing import add, mul, multiplied
from .solids import _refuse

_NEAREST = 1e-3  # of what lies beside or behind the camera, so that it is drawn far outside the frame


def _seen_point(of):
    """A point of the scene, as numbers or as it is at each moment: a point, or an object's centre."""
    if isinstance(of, Mobject):
        of = of.get_center() if is_view(of) else of.live.get_center()
    return as_point(of, "point")


class Camera3D(Mobject):
    """The view of a 3D scene. `scene.add(view)` makes the scene seen by it; a scene has one.

    It looks at `look_at` (a point, an object to keep in the middle as it moves, or a point that follows a value) from
    `distance` away. `azimuth` is where it stands round the vertical: 0 on the side of +x, `90*P.DEGREES` on that of
    +y, `-90*P.DEGREES` in front, where x runs to the right and y away. `elevation` is how high: 0 level with what it
    looks at, `90*P.DEGREES` straight above. So `Camera3D(distance=10, azimuth=-90*P.DEGREES, elevation=0)` stands at
    (0, -10, 0). `fov` is the angle from the bottom of the picture to its top. Angles are in radians. As it is made, a
    thing at the point it looks at is as large as a 2D one of the same size; a smaller distance with a wider angle
    (`distance=10, fov=45*P.DEGREES`) makes near things larger beside far ones.

    `view.azimuth`, `.elevation`, `.distance` and `.fov` are read and set, and may follow a value:
    `view.azimuth = P.time() * 0.1` goes slowly round. `view.animate.orbit(60*P.DEGREES)` and
    `view.animate.set(distance=5, look_at=ball)` move it. `view.project(point_or_object)` is where a thing of the scene
    is in the frame, for 2D words and arrows; `view.label(words, at=ball)` keeps words beside it."""

    _QUANTITIES = ("distance", "azimuth", "elevation", "fov")

    def __init__(self, look_at=C.ORIGIN, distance=20, azimuth=-60 * C.DEGREES, elevation=25 * C.DEGREES,
                 fov=2 * math.atan(4 / 20), *, near: float = 0.1, far: float = 1000.0, key: str | None = None):
        super().__init__(Camera(key=key, type_name="Camera3D"))
        self._target = [ValueTracker() for _ in range(3)]
        self._values = {name: ValueTracker() for name in self._QUANTITIES}
        self.set(look_at=look_at, distance=distance, azimuth=azimuth, elevation=elevation, fov=fov)
        node = self.node
        node.near, node.far = near, far
        node.vertical_fov = self.fov
        back, _, _ = self._axes()
        node.translation = tuple(add(t.value, mul(self.distance, b)) for t, b in zip(self._target, back))
        # From a camera that looks down its own -z with y up: tilted up from the ground, then turned round the vertical.
        tilt, turn = 0.5 * (math.pi / 2 - self.elevation), 0.5 * (self.azimuth + math.pi / 2)
        node.rotation = tuple(multiplied((0.0, 0.0, X.sin(turn), X.cos(turn)), (X.sin(tilt), 0.0, 0.0, X.cos(tilt))))

    def _axes(self):
        """Towards the camera, to the right and up in its picture, as directions of the scene."""
        ca, sa, ce, se = X.cos(self.azimuth), X.sin(self.azimuth), X.cos(self.elevation), X.sin(self.elevation)
        return (ce * ca, ce * sa, se), (-sa, ca, 0.0), (-se * ca, -se * sa, ce)

    # -- what it is made of ------------------------------------------------------------------
    @property
    def look_at(self):
        """The point it looks at."""
        return point([t.value for t in self._target])

    @look_at.setter
    def look_at(self, of) -> None:
        self.set(look_at=of)

    distance = property(lambda self: self._values["distance"].value, lambda self, v: self.set(distance=v))
    azimuth = property(lambda self: self._values["azimuth"].value, lambda self, v: self.set(azimuth=v))
    elevation = property(lambda self: self._values["elevation"].value, lambda self, v: self.set(elevation=v))
    fov = property(lambda self: self._values["fov"].value, lambda self, v: self.set(fov=v))

    def _stated(self, values: dict) -> list[tuple[ValueTracker, object]]:
        """Each tracker and what it is given, checked."""
        out = []
        for name, value in values.items():
            if name == "look_at":
                out += zip(self._target, _seen_point(value), strict=True)
                continue
            if name not in self._QUANTITIES:
                raise TypeError(f"Camera3D has no {name!r}: look_at, {', '.join(self._QUANTITIES)}")
            v = fold(value)
            if not is_expr(v):
                if not isinstance(v, float) or not math.isfinite(v):
                    _refuse(f"Camera3D({name}={value!r}): a number, or a value that changes")
                if name == "distance" and v <= 0:
                    _refuse(f"Camera3D(distance={v:g}): how far it stands from what it looks at, above 0")
                if name == "fov" and not 0 < v < math.pi:
                    _refuse(f"Camera3D(fov={v:g}): the angle from the bottom of the picture to its top, in radians, between "
                            "0 and pi: write it as 35*P.DEGREES")
            out.append((self._values[name], v))
        return out

    def set(self, **values) -> Camera3D:
        for tracker, value in self._stated(values):
            tracker.set_value(value)
        return self

    def orbit(self, azimuth=0.0, elevation=0.0) -> Camera3D:
        """Further round what it looks at, and higher, by these angles."""
        for name, by in (("azimuth", azimuth), ("elevation", elevation)):
            tracker = self._values[name]
            tracker.set_value(add(tracker.base, fold(by)))
        return self

    @property
    def animate(self) -> CameraMove:
        """`view.animate.orbit(azimuth, elevation)` and `view.animate.set(look_at=, distance=, azimuth=, elevation=,
        fov=)`, together or alone: each quantity goes from where it is then to what is stated, so that the camera swings
        round. `view.animate(run_time=4)` gives the timing."""
        return CameraMove(self)

    # -- the picture -------------------------------------------------------------------------
    def _in_frame(self, p) -> tuple:
        """Where `p` is drawn, (across, up), and how many units of the frame one of the scene takes there."""
        back, right, up = self._axes()
        v = [add(p[k], mul(-1.0, self._target[k].value)) for k in range(3)]
        dot = lambda a: add(add(mul(v[0], a[0]), mul(v[1], a[1])), mul(v[2], a[2]))  # noqa: E731
        deep = X.maximum(self.distance - dot(back), _NEAREST)
        k = float(current_theme().frame_y_radius) / (X.tan(0.5 * self.fov) * deep)
        return dot(right) * k, dot(up) * k, k

    def project(self, of) -> np.ndarray:
        """The point of the frame where a point of the scene, or an object's centre, is seen at each moment. A 2D object
        placed by it stays there: `label.always.next_to(view.project(ball), P.UP)`."""
        x, y, _ = self._in_frame(_seen_point(of))
        return point([x, y, 0.0])

    def label(self, words, at, side=C.UP, buff: float = 0.2):
        """`words` (any 2D object) beside a thing of the scene, on the `side` of the frame named, `buff` away from its
        edge there; returns them. They stay upright, at one size and in front of the scene while the camera or the thing
        moves."""
        p = _seen_point(at)
        x, y, k = self._in_frame(p)
        side = np.sign(np.asarray(side, float)[:2])
        if isinstance(at, Mobject):  # to the edge of its box, as far as that reaches over the frame
            _, right, up = self._axes()
            live = at if is_view(at) else at.live
            half = [0.5 * (live.get_critical_point(d)[i] - live.get_critical_point(-np.asarray(d))[i])
                    for i, d in enumerate((C.RIGHT, C.UP, C.OUT))]
            for i, axis in enumerate((right, up)):
                if side[i]:
                    reach = add(add(mul(half[0], abs(axis[0])), mul(half[1], abs(axis[1]))),
                                mul(half[2], abs(axis[2]) if is_expr(axis[2]) else abs(float(axis[2]))))
                    if i:
                        y = y + float(side[1]) * k * reach
                    else:
                        x = x + float(side[0]) * k * reach
        words.always.next_to(point([x, y, 0.0]), np.array([*side, 0.0]), buff=buff)
        return words


class CameraMove(Animation):
    """`view.animate`: each quantity of the camera from where it is when the animation starts to what the chain
    states."""

    def __init__(self, view: Camera3D, **timing):
        super().__init__(*view._target, *view._values.values(), **timing)
        self._view, self._ends = view, {}

    def __call__(self, **timing) -> CameraMove:
        self._guard_recording("__call__")
        if self._ends:
            raise TypeError("view.animate(...) takes its timing once, before its first method")
        return CameraMove(self._view, **timing)

    def set(self, **values) -> CameraMove:
        self._guard_recording("set")
        for tracker, value in self._view._stated(values):
            self._ends[tracker] = value, False
        return self

    def orbit(self, azimuth=0.0, elevation=0.0) -> CameraMove:
        self._guard_recording("orbit")
        for name, more in (("azimuth", azimuth), ("elevation", elevation)):
            tracker, more = self._view._values[name], fold(more)
            if is_expr(more) or more:
                value, by = self._ends.get(tracker, (0.0, True))
                self._ends[tracker] = add(value, more), by
        return self

    def changes(self) -> list[Change]:
        def moved(end, by):
            def value(p, cur):
                r = self.rate_func(p)
                return add(cur[0], mul(r, end if by else add(end, mul(-1.0, cur[0])))), 0.0
            return value

        return [Change(t.node, "value", moved(end, by)) for t, (end, by) in self._ends.items()]


__all__ = ["Camera3D"]
