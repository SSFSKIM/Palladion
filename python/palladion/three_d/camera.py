"""`Camera`: where a scene is seen from, as an author thinks of it (C5): `scene.camera`.

It looks at a point, from a distance, at two angles, and each of these is a value of its own that a script sets,
animates or lets follow another. The camera's place and turn are expressions of them, so a move from one view to
another goes round what it looks at and never through it."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core import Camera as CameraNode
from palladion.mobject.frame import add, mul, multiplied
from palladion.mobject.handle import Mobject, is_view
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import as_point, fold, is_expr, point
from palladion.plot.camera import Camera as FrameCamera
from palladion.plot.camera import CameraFrame
from palladion.theme import constants as C
from palladion.theme.default import current_theme
from palladion.timeline.animation import Animation, Change

from .copies import Copy
from .solids import _refuse

_NEAREST = 1e-3  # of what lies beside or behind the camera, so that it is drawn far outside the frame


def _seen_point(of):
    """A point of the scene, as numbers or as it is at each moment: a point, or an object's centre."""
    if isinstance(of, Mobject):
        of = of.get_center() if is_view(of) else of.live.get_center()
    elif isinstance(of, Copy):
        of = of.get_center()
    return as_point(of, "point")


class Camera(FrameCamera, Mobject):
    """What a scene is seen by. Every scene has one, `scene.camera`; `Scene(camera=Camera(look_at=..., azimuth=...))` gives
    it one of your own. Its `frame` is the 2D view, as in Manim. The rest is for 3D content:

    It looks at `look_at` (a point, an object to keep in the middle as it moves, or a point that follows a value) from
    `distance` away. `azimuth` is where it stands round the vertical: 0 on the side of +x, `90*P.DEGREES` on that of
    +y, `-90*P.DEGREES` in front, where x runs to the right and y away. `elevation` is how high: 0 level with what it
    looks at, `90*P.DEGREES` straight above. So `Camera(distance=10, azimuth=-90*P.DEGREES, elevation=0)` stands at
    (0, -10, 0). `fov` is the angle from the bottom of the picture to its top. Angles are in radians. As it is made, a
    thing at the point it looks at is as large as a 2D one of the same size; a smaller distance with a wider angle
    (`distance=10, fov=45*P.DEGREES`) makes near things larger beside far ones.

    `look_at`, `distance`, `azimuth`, `elevation` and `fov` are read and set, and may follow a value:
    `scene.camera.azimuth = P.expr.time() * 0.1` goes slowly round. `scene.camera.animate.orbit(60*P.DEGREES)` and
    `scene.camera.animate.set(distance=12, look_at=ball)` move it. `scene.camera.project(point_or_object)` is where a
    thing of the scene is in the frame, for 2D words and arrows; `scene.camera.label(words, at=ball)` keeps words
    beside it."""

    _QUANTITIES = ("distance", "azimuth", "elevation", "fov")

    def __init__(self, look_at=C.ORIGIN, distance=20, azimuth=-60 * C.DEGREES, elevation=25 * C.DEGREES,
                 fov=2 * math.atan(4 / 20), *, near: float = 0.1, far: float = 1000.0, key: str | None = None):
        Mobject.__init__(self, CameraNode(key=key, type_name="Camera"))
        self._scene = None  # the scene it is given to
        self._posed = False  # whether its 3D pose was used: a scene of 2D things alone holds no 3D camera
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
        self._posed = True  # stated by an author who made it; `_of_scene` makes a scene's own

    def _give(self, scene) -> Camera:
        if self._scene is not None and self._scene is not scene:
            raise ValueError("this Camera is another scene's: a scene has a camera of its own")
        self._scene, self.frame = scene, CameraFrame(scene)
        return self

    __repr__ = Mobject.__repr__

    def _axes(self):
        """Towards the camera, to the right and up in its picture, as directions of the scene."""
        ca, sa, ce, se = X.cos(self.azimuth), X.sin(self.azimuth), X.cos(self.elevation), X.sin(self.elevation)
        return (ce * ca, ce * sa, se), (-sa, ca, 0.0), (-se * ca, -se * sa, ce)

    # -- what it is made of ------------------------------------------------------------------
    @property
    def look_at(self):
        """The point it looks at."""
        self._posed = True
        return point([t.value for t in self._target])

    @look_at.setter
    def look_at(self, of) -> None:
        self.set(look_at=of)

    distance = property(lambda self: self._quantity("distance"), lambda self, v: self.set(distance=v))
    azimuth = property(lambda self: self._quantity("azimuth"), lambda self, v: self.set(azimuth=v))
    elevation = property(lambda self: self._quantity("elevation"), lambda self, v: self.set(elevation=v))
    fov = property(lambda self: self._quantity("fov"), lambda self, v: self.set(fov=v))

    def _quantity(self, name: str):
        self._posed = True
        return self._values[name].value

    def _stated(self, values: dict) -> list[tuple[ValueTracker, object]]:
        """Each tracker and what it is given, checked."""
        self._posed = True
        out = []
        for name, value in values.items():
            if name == "look_at":
                out += zip(self._target, _seen_point(value), strict=True)
                continue
            if name not in self._QUANTITIES:
                raise TypeError(f"Camera has no {name!r}: look_at, {', '.join(self._QUANTITIES)}")
            v = fold(value)
            if not is_expr(v):
                if not isinstance(v, float) or not math.isfinite(v):
                    _refuse(f"Camera({name}={value!r}): a number, or a value that changes")
                if name == "distance" and v <= 0:
                    _refuse(f"Camera(distance={v:g}): how far it stands from what it looks at, above 0")
                if name == "fov" and not 0 < v < math.pi:
                    _refuse(f"Camera(fov={v:g}): the angle from the bottom of the picture to its top, in radians, between "
                            "0 and pi: write it as 35*P.DEGREES")
            out.append((self._values[name], v))
        return out

    def set(self, **values) -> Camera:
        for tracker, value in self._stated(values):
            tracker.set_value(value)
        return self

    def orbit(self, azimuth=0.0, elevation=0.0) -> Camera:
        """Further round what it looks at, and higher, by these angles."""
        self._posed = True
        for name, by in (("azimuth", azimuth), ("elevation", elevation)):
            tracker = self._values[name]
            tracker.set_value(add(tracker.base, fold(by)))
        return self

    @property
    def animate(self) -> CameraMove:
        """`scene.camera.animate.orbit(azimuth, elevation)` and `.animate.set(look_at=, distance=, azimuth=, elevation=,
        fov=)`, together or alone: each quantity goes from where it is then to what is stated, so that the camera swings
        round. `scene.camera.animate(run_time=4)` gives the timing."""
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
        placed by it stays there: `label.always.next_to(scene.camera.project(ball), P.UP)`."""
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

    def __init__(self, view: Camera, **timing):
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
        self._view._posed = True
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


def camera_of(scene) -> Camera:
    """`scene.camera`: the one the scene was given, or its own, made when first asked for."""
    held = scene.__dict__.get("_camera_handle")
    if held is None:
        held = scene._camera_handle = Camera()._give(scene)
        held._posed = False
    return held


def default_pose(tree) -> CameraNode | None:
    """The camera written for a scene that shows 3D content and poses none: `tree` is its nodes, each with its parent's
    place among them."""
    from palladion.core import Node, Surface

    nodes = [n for n, _ in tree]
    if any(isinstance(n, CameraNode) for n in nodes):
        return None
    of = next((n for n in nodes if isinstance(n, Surface) or n.embedding == Node.EMBEDDINGS["planar_in_world"]), None)
    if of is None:
        return None
    made = Camera().node
    camera = CameraNode(key="palladion.default_camera")
    for name in ("translation", "rotation", "vertical_fov"):
        setattr(camera, name, tuple(_at_start(c) for c in made.current(name)) if name != "vertical_fov" else
                _at_start(made.current(name)))
    camera.site = of.site  # a report on it names what it is there for
    return camera


def _at_start(e) -> float:
    from palladion.core.lighting import _Start

    return float(_Start().at_start(e)) if is_expr(e) else float(e)


__all__ = ["Camera"]
