"""`P.View`: what a camera sees of the scene, as an object (C7; package.fbs View, docs/doperpowers/specs/2026-12-25-views.md).

It is a rectangle painted with a Footage, as a video is, whose source is the scene itself. What it sees is held by handles (`Seeing`)
until the timeline is compiled, since what stands for an object is known then: `place` writes it as the package has it, just before the
2D camera's group is put in (`timeline/view.py`), and gives a view of a part of a drawn picture its frame, a group beside that one."""

from __future__ import annotations

import dataclasses
import math
import os

import numpy as np

from palladion import expr as X
from palladion.core import Footage, Group, ImagePaint, Light, Node, Tracker
from palladion.core.footage import View as Seen
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.paint.videos import Playing, VideoPaint, _finite

from . import stage as _stage
from .handle import Mobject, family_nodes, is_view
from .membership import everything
from .shot import Shot, shot
from .stage import Stage
from .tracker import ValueTracker
from .values import as_point, fold, is_expr, point
from .video import _Plays, _Second, _Speed

FRAME_TYPE = "ViewFrame"
_ANY = [False]  # whether this process has a view: a scene of none pays nothing


@dataclasses.dataclass(frozen=True)
class TheScene:
    """The scene as a video: what `Playing` asks of a file."""

    name: str = "the scene"
    seconds: float = math.inf
    rate: float = 60.0
    plate = None

    @property
    def media(self) -> TheScene:
        return self


@dataclasses.dataclass(frozen=True, eq=False)
class Seeing:
    """What a view sees, as its author said it. `ratio`: how many times as wide as high its frame is."""

    camera: object  # a P.Camera, or None for the scene's
    window: object  # an object whose box is what it shows, or None
    stage: object  # a P.Stage, or None: the scene, or the stage that what it names stands on
    only: tuple | None
    exclude: tuple
    ratio: float
    site: tuple
    given: tuple = ()  # (a tracker, the components of what it is there)
    shot: Shot | None = None  # another scene, and then none of the others
    sights: list = dataclasses.field(default_factory=list)  # of `project`: (the values it gave, the camera or None, the point)


def _objects(given, what: str) -> tuple:
    out = tuple(given) if isinstance(given, (list, tuple)) else (given,)
    for m in out:
        if not isinstance(m, Mobject):
            raise TypeError(f"P.View({what}=): an object of the scene or a list of them, not {type(m).__name__}")
    return out


class View(_Plays):
    """What a camera sees of this scene, as a picture in it, which goes on as the scene does. It is an object as any other: place
    it, scale it, turn it, cut it with `P.Layer(view, clip=shape)`, fade it in.

        window = P.Rectangle(width=2, height=1.1).move_to(leaf)
        inset = P.View(window, width=5).to_corner(P.UR)        # the part of a drawn picture that lies in the window, enlarged
        scene.play(window.animate.move_to(root))               # and the inset goes along
        closer = P.View(leaf, width=4)                         # where the leaf is, with it
        inset = P.View(P.Camera(look_at=well, distance=4), width=4, height=4)   # a 3D scene through another camera
        plan = P.View(P.Camera(elevation=P.PI/2), exclude=roof)                 # without the roof, its light and shadow too
        whole = P.View(width=3)                                # the scene's own picture, small
        inside = P.View(P.Stage(membrane, pores), width=4)     # a set beside the scene, which it alone shows
        memory = P.View("shots/area.py", trim=(12.5, 20), width=5)              # another scene, by its script

    An object given first says where to look: the view shows what lies in its box, and follows it. One that was never added is not
    drawn and marks the place all the same. An outline without a fill, as this rectangle, is a window: it isn't in the picture itself,
    and the view has its shape, so a `P.Circle` makes a round magnifier. `only=` shows some objects and nothing else, under the
    scene's lamps unless it names one; `exclude=` leaves some out, in place of the window (`exclude=[]`: nothing). A view never shows
    itself, nor what `fix_in_frame()` holds, unless `only=` names it; through a camera of its own it shows no flat drawing but what `only=` names. The scene's effects and finish are
    not in it.

    `given=` has it work with another value of a tracker: `P.View(given={mass: 4})` beside `P.View()` is the same machine, heavy and
    light, and `given={rate: 2 * rate.value}` what twice the rate would do. Whatever follows the tracker is worked out anew there, but
    what a row or a grid laid out keeps the scene's place.

    Without a size it is as large as fits the frame. With `trim`, `speed`, `loop`, `delay` or `time` it shows another moment, as a
    video does, the scene being the file: `P.View(time=8, speed=0)` is the scene as it stood at 8 s, and `inset.animate.set(speed=0)`
    holds the picture that it has then.

    A script's name, `P.View("shots/area.py")`, shows the scene that it makes, as a video of it would be shown, without its sound: from
    its start when the view comes on screen, `trim`, `speed`, `loop`, `delay` and `time` as of a video, sharp at whatever size. It is
    that scene's own picture, whole, with its look and its finish. Of a film's script `scene=` names one.

    `inset.project(thing)` is where a thing is seen in it, for a line or a word beside it."""

    def __init__(self, through=None, *, camera=None, only=None, exclude=None, given=None, scene: str | None = None, width: float | None = None, height: float | None = None,
                 trim=None, speed=None, loop=None, delay=None, time=None, opacity: float = 1, **kwargs):
        from palladion.theme.default import current_theme
        from palladion.three_d.camera import Camera

        window = stage = other = None
        if isinstance(through, (str, os.PathLike)):
            if said := [k for k, v in (("camera", camera), ("only", only), ("exclude", exclude), ("given", given)) if v is not None]:
                raise TypeError(f"P.View({os.fspath(through)!r}, {', '.join(said)}=): another scene is shown whole, as it is made: say that in its script")
            if scene is not None and (not isinstance(scene, str) or not scene):
                raise TypeError(f"P.View(scene=): the name of a scene of that script's P.Film, not {scene!r}")
            other = shot(through, scene, call_site())
        elif scene is not None:
            raise TypeError("P.View(scene=) names a scene of another script, which comes first: P.View(\"film.py\", scene=\"area\")")
        elif isinstance(through, Stage):
            stage = through
        elif isinstance(through, Camera):
            if camera is not None:
                raise TypeError("P.View(camera, camera=...): one camera")
            camera = through
        elif isinstance(through, Mobject):
            window = through
        elif through is not None:
            raise TypeError(f"P.View takes a P.Camera, a P.Stage, an object whose place it shows or another scene's script, not {type(through).__name__}")
        if camera is not None and not isinstance(camera, Camera):
            raise TypeError(f"P.View(camera=): a P.Camera, not {type(camera).__name__}")
        if camera is not None and window is not None:
            raise NotImplementedError("P.View(window, camera=...): a part of what another camera sees is not built yet: bring that camera "
                                      "nearer, or narrow its fov")
        if camera is not None and camera._scene is None:  # the scene's own keeps what is said of its picture
            _no_finish(camera)
        if window is not None and is_view(window):
            raise TypeError("P.View(x.live): give it the object itself, which it follows")
        for name, value in (("width", width), ("height", height)):
            if value is not None and (is_expr(fold(value)) or not math.isfinite(value) or value <= 0):
                raise ValueError(f"P.View({name}=): a number above 0, not {value!r}; scale the view to change its size")
        theme = current_theme()
        full = 2 * float(theme.frame_x_radius), 2 * float(theme.frame_y_radius)
        if width is not None and height is not None:
            ratio = width / height
            if other is not None and abs(ratio / other.ratio - 1) > 1e-6:
                raise ValueError(f"P.View(): {other.name}'s picture keeps its proportions: give a height or a width")
            if other is None and camera is None and window is None and stage is None and abs(ratio * full[1] / full[0] - 1) > 1e-6:
                raise ValueError("P.View(): the scene's own picture keeps its proportions: give a height or a width. For a part of it, "
                                 "give the part first: P.View(P.Rectangle(...), width=, height=)")
        elif window is not None:
            wide, high = map(float, _at_first((window.width, window.length_over_dim(1))))
            if not (wide > 0 and high > 0):
                raise ValueError(f"P.View({window!r}): it has no width or no height: say the view's own, width= and height=, or give a "
                                 "rectangle round it")
            ratio = wide / high
        elif other is not None:
            ratio = other.ratio
        else:
            ratio = full[0] / full[1]
        if width is None:
            width = height * ratio if height is not None else min(full[0], full[1] * ratio)
        only = None if only is None else _objects(only, "only")
        if only == ():
            raise ValueError("P.View(only=[]) shows nothing")
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self._what, _ANY[0] = "View" if other is None else f"View of {other.name}", True
        says = {"trim": trim, "speed": speed, "loop": loop, "delay": delay, "time": time}
        says = {k: v for k, v in says.items() if v is not None}
        outline = window is not None and _is_outline(window)
        out = (window,) if exclude is None and outline else () if exclude is None else _objects(exclude, "exclude")
        self.seeing = Seeing(camera, window, stage, only, out, ratio, call_site(), _given(given), other)
        self.playing = Playing.of(other or TheScene(), self._what, **says)
        if says and any(map(is_expr, (c for _, value in self.seeing.given for c in value))):
            raise NotImplementedError(f"P.View(given=, {', '.join(says)}=): of another moment of the scene, a tracker's value is told by a number "
                                      "so far")
        if self.playing.loop and trim is None and other is None:
            raise ValueError("P.View(loop=): the scene has no end yet: say which seconds of it go round, trim=(2, 4)")
        self.trackers = _Speed(self.playing.speed), _Second(0 if self.playing.time is None else self.playing.time)
        x, y = width / 2, width / ratio / 2
        if outline:
            at = _own_points(window)
            low, high = at.min(0), at.max(0)
            self.set_points((at - (low + high) / 2) * (2 * x / (high[0] - low[0]), 2 * y / (high[1] - low[1]), 0))
        else:
            self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        self._goes_along = not says and other is None
        shown = self._footage()
        self._shows(ImagePaint(None, footage=shown, type_name="View").add(shown), 2 * x, 2 * y)

    def _footage(self) -> Footage:
        """A node of the package that has its picture."""
        shown = Footage(view=Seen(), label=repr(self))
        shown.playing, shown.seeing, shown.live, shown.shown_by = self.playing, self.seeing, self._goes_along, self
        return shown

    def _stage(self) -> Stage | None:
        """The stage that it sees."""
        s = self.seeing
        return s.stage or next((x for m in (s.window, *(s.only or ())) if m is not None and (x := _stage.of(m)) is not None), None)

    def _camera(self):
        """What it is seen by, where that is not the scene's own."""
        if self.seeing.camera is not None or self.seeing.window is not None:
            return self.seeing.camera
        stage = self._stage()
        return stage.camera if stage is not None and stage._deep() else None

    @property
    def time(self):
        """The second of the scene that it shows, as it is at each moment."""
        shown = self.node.fill_paint.node.footage
        shown.asked = True
        return shown.read("value", 0)

    # -- where a thing is seen in it --------------------------------------------------------------------
    def project(self, of) -> np.ndarray:
        """Where in the scene's picture the centre of an object, or a point, is seen in the view, at each moment:
        `P.Line(inset, inset.project(well))`."""
        from palladion.three_d.copies import Copy

        shown, seeing = self.node.fill_paint.node.footage, self.seeing
        if seeing.shot is not None:
            raise NotImplementedError("project(): of a view of another scene, whose things this one doesn't know: say where in it, "
                                      "`view.point_from_proportion` or `view.get_corner(P.UL) + ...`")
        if seeing.given:
            raise NotImplementedError("project(): of a view with given=, whose things stand elsewhere than the scene's: put the label or the "
                                      "line beside the thing itself, in the scene, and both pictures have it")
        high = 1.0  # of the view's frame, in what (x, y) are told in
        if isinstance(of, Mobject) and _flat(of):
            from .world import seen_node

            live = of if is_view(of) else of.live
            p, node = live.get_center(), seen_node(vars(of).get("_real", of))
            a, b, c, d, e, f = (node.read_seen(i, through=shown) for i in range(6))
            x, y, high = a * p[0] + c * p[1] + e, b * p[0] + d * p[1] + f, _full_height()
        elif (camera := self._camera()) is not None or self._stage() is None and seeing.window is None and isinstance(of, (Mobject, Copy)):
            from palladion.three_d.camera import _seen_point

            # What the camera is told on a later line counts too, and the scene's own isn't known yet: `sights` says it in the compile.
            p, high = _seen_point(of), _full_height()
            x, y = (X.lift(ValueTracker(0.0).get_value()) for _ in range(2))
            seeing.sights.append(((x, y), camera, p))
        elif seeing.window is not None:
            p = as_point(of, "project")
            cx, cy, high = _framed(seeing, seeing.window.live)
            x, y = p[0] - cx, p[1] - cy
        elif self._stage() is not None:
            p = as_point(of, "project")
            x, y, high = p[0], p[1], _full_height()
        else:
            raise NotImplementedError("project(point): of a view of the scene's own picture, give an object: `inset.project(well)`, or a "
                                      "`P.Dot` that stands there")
        u, v = x / (high * seeing.ratio) + 0.5, y / high + 0.5
        a, b, c, d, e, f = self.node.fill_paint.place
        x, y = a * u + c * v + e, b * u + d * v + f
        world = [self.node.read_world(k) for k in (0, 1, 4, 5, 12, 13)]
        return point([world[0] * x + world[2] * y + world[4], world[1] * x + world[3] * y + world[5], 0.0])


class ViewPaint(VideoPaint):
    """What a camera sees of this scene as a colour, as `P.VideoPaint` has a video: a mirror's or a monitor's picture on a thing in 3D,
    or in a shape's fill.

        screen = P.Box(3.2, .1, 1.8, color=P.BLACK, emission=P.ViewPaint(P.Camera(look_at=door, distance=6)))   # a monitor
        poster = P.Box(3.2, .1, 1.8, color=P.ViewPaint("shots/area.py"))                                       # lit by the room
        lens = P.Circle(1, fill_color=P.ViewPaint(leaf, only=leaf, width=2), fill_opacity=1)

    It takes what `P.View` takes to say what is seen and when, `ratio=` for how many times as wide as high its picture is, and lies as an
    `ImagePaint` does, by the same words but `color=`, `crop=` and `pixelated=`. Of a surface it is the colour or the emission; what of its light falls
    on other things is a mean grey's. It doesn't show what wears it. A shader reads one as a texture:
    `P.ShaderPaint("glass.slang", "Rain", behind=P.ViewPaint())`."""

    SHOWS = ("color", "emission")

    def __init__(self, through=None, *, camera=None, only=None, exclude=None, given=None, scene: str | None = None, ratio: float | None = None, trim=None, speed=None, loop=None,
                 delay=None, time=None, color=None, **place):
        if color is not None or place.get("crop") is not None:
            raise ValueError("P.ViewPaint is painted in its own colours, and whole: color= and crop= are an ImagePaint's")
        if place.get("pixelated"):
            raise ValueError("P.ViewPaint(pixelated=): a view is drawn as large as it is seen, so it has no pixels of its own to keep square")
        if ratio is not None and (is_expr(ratio) or not math.isfinite(ratio) or ratio <= 0):
            raise ValueError(f"P.ViewPaint(ratio=): how many times as wide as high its picture is, a number above 0, not {ratio!r}")
        size = {} if ratio is None else {"width": float(ratio), "height": 1.0}
        self._view = View(through, camera=camera, only=only, exclude=exclude, given=given, scene=scene, trim=trim, speed=speed, loop=loop, delay=delay, time=time, **size)
        super().__init__(None, **place)

    def _take(self, _) -> None:
        del self._says
        self.playing, self.name = self._view.playing, self._view._what
        # As opaque as it is, and of its proportions.
        self.pixels = np.broadcast_to(np.full(4, 255, np.uint8), (1000, max(1, round(1000 * self._view.seeing.ratio)), 4))

    def shown(self) -> Footage:
        return self._view._footage()


def _given(given) -> tuple:
    if given is None:
        return ()
    if not isinstance(given, dict) or not given:
        raise TypeError("P.View(given=): the trackers with the value that each has there, `{mass: 4}`")
    out = []
    for tracker, value in given.items():
        if not isinstance(tracker, ValueTracker):
            raise TypeError(f"P.View(given=): a P.ValueTracker, not {type(tracker).__name__}")
        value = value._of(value._get_tracked()) if isinstance(value, ValueTracker) else value
        out.append((tracker, tuple(tracker._components(value))))
    return tuple(out)


def _no_finish(camera) -> None:
    if camera._finish._said:
        words = ", ".join(sorted(camera._finish._said))
        raise ValueError(f"P.View: {words} of a view's camera: what is done to the finished picture is the scene's, `scene.camera`")


def _is_outline(window) -> bool:
    """Whether it is a closed shape and nothing else, with no fill."""
    from .vmobject import VMobject

    if not isinstance(window, VMobject) or window.submobjects or window.node is None:
        return False
    points = _own_points(window)
    return len(points) > 3 and np.allclose(points[0], points[-1], atol=1e-6) and fold(window.get_fill_opacity()) == 0


def _own_points(window) -> np.ndarray:
    """Its points as numbers, as it is first; of one that follows something, as they lie to each other, wherever that is."""
    return _at_first(window.points) if window.points.dtype == object else np.asarray(window.points, float)


def _at_first(values) -> np.ndarray:
    """`values` as numbers, before anything moves. Where another object is counts as the middle: it is a place, and no size."""
    from palladion.plot.regions import at_base

    away = lambda e: X.const(0.0) if e.op == X.Op.Read and e.owner.channel != "property" else None  # noqa: E731
    return at_base(X.replace_leaves([X.lift(v) for v in np.ravel(np.asarray(values, object))], away), "P.View").reshape(np.shape(values))


def _full_height() -> float:
    from palladion.theme.default import current_theme

    return 2 * float(current_theme().frame_y_radius)


def _flat(of) -> bool:
    from palladion.three_d.camera import _drawn

    return _drawn(of)


def _framed(seeing: Seeing, box) -> tuple:
    """The middle and the height of what the view shows, the whole box of `box` in it."""
    c = box.get_center()
    high, by_width = box.length_over_dim(1), box.width / seeing.ratio
    if any(map(is_expr, (c[0], c[1], high, by_width))):
        return c[0], c[1], X.maximum(X.maximum(high, by_width), 1e-6)
    return float(c[0]), float(c[1]), max(float(high), float(by_width), 1e-6)


# -- before the scene is handed over ------------------------------------------------------------------------------------
def _all(handles, effects=()) -> list[View]:
    """The views among what a scene holds, on its things and in its effects, and those that stand on the stages which these show."""
    found = {id(v): v for e in effects for v in _worn(e)}
    todo, left = list(found.values()), [handles]
    while left or todo:
        if left:
            new = [v for m in everything(left.pop()) for v in ([m] if isinstance(m, View) else _worn(m.node)) if id(v) not in found]
            todo += new
            found.update((id(v), v) for v in new)
        elif (stage := todo.pop()._stage()) is not None:
            left.append([stage])
    return list(found.values())


def _worn(node) -> list[View]:
    """Those that a thing of this node is painted with, or that a shader reads which it wears."""
    from palladion.core.shaders import Shader

    out, left, seen = [], [node], set()
    while left:
        n = left.pop()
        if n is None or id(n) in seen:
            continue
        seen.add(id(n))
        if isinstance(n, Footage):
            out += [n.shown_by] if "seeing" in vars(n) else []
            continue
        left += [use.node for use in (getattr(n, "fill_paint", None), getattr(n, "stroke_paint", None)) if use is not None]
        left += n.children if isinstance(n, ImagePaint) else [c for c in n.children if isinstance(c, ImagePaint)]
        left += n.makers() if isinstance(n, Shader) else [x for x in (getattr(n, "shader", None),) if isinstance(x, Shader)]
    return out


def settle(scene, layers: bool) -> list[View]:
    """Before the scene is handed over: the stages that it has to do with are on it, each with the cameras it is seen by, and those
    are ready, as the scene's own is. Its views. `layers`: some of the scene stands in the world."""
    views = _all([*scene._handles, *scene._timeline_handles()], scene.core.effects) if _ANY[0] else []
    for stage in _stage.used(scene, views):
        if not any(m is stage for m in scene._handles):
            scene._handles.append(stage)
        for v in views:
            if v._stage() is stage and (camera := v._camera()) is not None:
                if camera is scene.__dict__.get("_camera_handle"):
                    raise ValueError(f"{v!r}: it sees a stage through the scene's own camera: give it another, or `cell.camera`")
                stage._holds(camera)
        for camera in stage._cameras():
            _no_finish(camera)
            camera._begin_beside(scene, False)
    if seen_by := _cameras(scene, views):
        scene.camera._posed = True  # among several the package names the scene's own
        scene._handles.extend(c for c in seen_by if not any(m is c for m in scene._handles))
        for camera in seen_by[1:]:
            camera._begin_beside(scene, layers)
    return views


def faced(m, views: list, own):
    """The camera that words facing the camera are turned to: `own`, the scene's, or of what stands on a stage the one that it is seen
    by there."""
    if (stage := _stage.of(m)) is None:
        return own
    from palladion.three_d.facing import Facing

    words = [x for x in m.get_family() if isinstance(x, Facing)] or [m]
    held = lambda things: {id(x) for x in everything(things or ())}  # noqa: E731
    eyes = {}
    for v in views:
        if v._stage() is not stage or (camera := v._camera()) is None:
            continue
        only, out = held(v.seeing.only), held(v.seeing.exclude)
        if any(id(w) not in out and (v.seeing.only is None or id(w) in only) for w in words):
            eyes[id(camera)] = camera
    if len(eyes) > 1:
        raise ValueError(f"{m!r}: its words face the camera, and views show it on its stage through {len(eyes)} cameras: leave its words out of "
                         "all but one, `P.View(camera, only=..., exclude=...)`, or see it through one camera")
    return next(iter(eyes.values()), stage.camera if stage._deep() else None)


def _cameras(scene, views: list) -> list:
    """The cameras of the views of the scene itself, and the scene's own first where they need it."""
    out, own = [], False
    for m in views:
        if m._stage() is None:
            camera = m.seeing.camera
            if camera is not None and camera is not scene.__dict__.get("_camera_handle"):
                _no_finish(camera)
            own = own or any(through is None for _, through, _ in m.seeing.sights)
            if camera is not None and camera is not scene.__dict__.get("_camera_handle") and not any(c is camera for c in out):
                if camera._scene is not None:
                    raise ValueError(f"{m!r}: its camera is another scene's")
                out.append(camera)
    return [scene.camera, *out] if out or own else []


# -- in the compile -----------------------------------------------------------------------------------------------------
def in_world(room: Node):
    from palladion.timeline.view import in_world

    return in_world(room, cameras=False)


def views(root: Node) -> list[Footage]:
    from palladion.timeline.view import _subtree

    return [n for n in _subtree(root) if isinstance(n, Footage) and "seeing" in vars(n)] if _ANY[0] else []


def sights(scene) -> dict:
    """By the values that `View.project` gave, where the thing is seen: as the cameras are after the script's last line."""
    out = {}
    for seeing in {id(n.seeing): n.seeing for n in views(scene.core.root)}.values():
        for values, camera, p in seeing.sights:
            if camera is None or camera is scene.__dict__.get("_camera_handle"):
                x, y, _ = scene.camera._seen_at(p)
            else:
                x, y, _ = camera._in_frame(p)
                if "lens_shift" in camera.node.stated_properties():
                    x, y = x + camera.node.read("lens_shift", 0), y + camera.node.read("lens_shift", 1)
            out.update((id(v), X.lift(w)) for v, w in zip(values, (x, y), strict=True))
    return out


def windows(root: Node) -> list:
    """`(what shows it, the middle and the height)` of each part of the picture that a view shows, as it goes."""
    return [(n, _framed(n.seeing, _where(n.seeing, root))) for n in views(root) if n.seeing.window is not None]


def frames(scene) -> list:
    """The expressions that the views' frames will hold, for the values they read, which must be on the scene."""
    root = scene.core.root
    return [e for _, shown in windows(root) for e in shown if is_expr(e)] + [
        c for n in views(root) for _, value in n.seeing.given for c in value if is_expr(c)]


def _where(seeing: Seeing, root: Node):
    """The window as it goes, or where its author left it if it is never on the scene."""
    there = any(_attached(x, root) for x in family_nodes([seeing.window], "P.View"))
    return seeing.window.live if there else seeing.window


def place(scene, compiler) -> tuple[list[Group], list[Group]]:
    """Writes what each view on the scene sees, by its nodes. The frames of those that have one: of the scene, and of a stage."""
    from palladion.timeline.view import _subtree

    followers = compiler.__dict__.get("followers")
    followed = followers.windows if followers is not None else {}  # where another took the place of the window
    root = scene.core.root
    frames, beside = [], []
    own = scene.__dict__.get("_camera_handle")
    _stage.hide(root)
    for node in _stage.spaces(root):  # what takes the place of a thing on a stage stands on it too, and what is made about one
        for n in _nodes(compiler, (_stage.of(node),), root, root, copies=True):
            if n.parent is root and n is not node:
                root.children.remove(n)
                n.parent = node
                node.children.append(n)
    for n in views(root):
        s, shown = n.seeing, n.shown_by
        v = n.view = Seen()
        if s.shot is not None:
            v.shot, v.blobs, v.size = s.shot.package, s.shot.blobs, s.shot.shape
            continue
        high = float(scene.core.frame_size[1])
        stage, camera = shown._stage(), shown._camera()
        room = root if stage is None else stage.node
        for m in (s.window, *(s.only or ()), *s.exclude) if stage is not None else ():
            if m is not None and _stage.of(m) is not stage and any(_attached(x, root) for x in family_nodes([m], "P.View")):
                raise DiagnosticError("VIEW_INVALID", f"{shown!r} shows {stage!r}, and {m!r} is not on it: a view sees one stage, or the scene",
                                      *s.site[:2])
        if camera is not None and camera is not own:
            v.camera = camera.node
            if stage is None:
                scene.core.camera = scene.camera.node
        if camera is not None or s.window is not None or stage is not None:
            v.size = high * s.ratio, high
        if s.only is not None or stage is not None:
            v.only = _nodes(compiler, s.only, root, room) if s.only is not None else (room,)
            if not v.only:
                raise DiagnosticError("VIEW_INVALID", "P.View(only=...): nothing of what it is to show is in the scene", *s.site[:2])
            v.lamps = s.only is not None and not any(isinstance(x, Light) for n in v.only for x in _subtree(n))
        v.but = _nodes(compiler, s.exclude, root, room)
        for more in compiler.shapes.not_of(s.exclude, v.but):
            play = more.shape.item
            raise DiagnosticError("VIEW_INVALID", f"P.View(exclude=...): the {type(play).__name__} at {play.site[0]}:{play.site[1]} drew more shapes "
                                  "out of a part that is left out, which belong to the whole and would be left out with it. Leave the whole out, "
                                  "or write ReplacementTransform(x, y) for that change, and leave out the parts of y", *s.site[:2])
        v.but += tuple(p.node for p in compiler.shapes.not_of(s.only or (), v.only or ()))
        for tracker, _ in s.given:
            if (at := tracker.node.__dict__.get("_counted_on")) is not None:
                raise DiagnosticError("VIEW_UNSUPPORTED", f"{shown!r} gives {tracker!r} another value, and line {at[1]} of {at[0]} reads its `base`, a "
                                      "plain number, which would stand in both pictures: read `value` there", *s.site[:2])
        v.given = tuple((tracker.node, value) for tracker, value in s.given)
        if s.window is not None:
            x, y, h = followed.get(id(n)) or _framed(s, _where(s, root))
            k = high / h
            v.frame = Group(type_name=FRAME_TYPE)
            v.frame.site = s.site
            v.frame.scale, v.frame.translation, v.frame.stroke_scale = (k, k, 1.0), (-k * x, -k * y, 0.0), k
            (frames if stage is None else beside).append(v.frame)
            if stage is not None and (found := in_world(room)) is not None:
                raise DiagnosticError("VIEW_UNSUPPORTED", f"P.View(window) enlarges a part of a drawn picture, and {stage!r} holds {found[1]}: "
                                      "look at it through a camera, P.View(cell, camera=P.Camera(look_at=..., distance=...))", *s.site[:2])
    return frames, beside


def leave_out(root: Node, fixed: list[Node]) -> None:
    """Of a scene without a view group, which tells the engine what the camera moves: what is fixed in the frame is in no view of the
    scene but by name."""
    for n in views(root):
        if n.view.shot is None and n.view.only is None:
            n.view.but = tuple(dict.fromkeys((*n.view.but, *fixed)))


def _attached(n: Node, root: Node) -> bool:
    while n is not None and n is not root:
        n = n.parent
    return n is root


def _nodes(compiler, handles: tuple, root: Node, room: Node, copies: bool = False) -> tuple:
    """The nodes on the scene, or in the `room` of a stage, that stand for `handles`: theirs, those of what takes the place of one
    of them or draws it meanwhile, and of what is made about one. Where a group is replaced of which a part is named, it is what
    that part turns into. What is made from a copy of one is another thing, but where `copies` are asked for."""
    from .world import _about, _above, _below

    if not handles:
        return ()
    of: dict[int, bool] = {}
    out: list[Node] = []

    def held(n) -> bool:
        return id(n) in of or any(id(a) in of for a in _above(n))

    def add(nodes) -> bool:
        got = [n for n in nodes if _attached(n, root) and not isinstance(n, Tracker) and not held(n)]
        of.update((id(n), True) for n in got)
        out.extend(got)
        return bool(got)

    add([*family_nodes(list(handles), "P.View"), *compiler.shapes.carriers(handles)])
    wholes, parts, drawn = _successors(compiler, copies)
    more = True
    while more:
        more = False
        for new, old in wholes:
            was = [n for n in old if _attached(n, root) and not isinstance(n, Tracker)]
            if was and all(map(held, was)):
                more = add(new) or more
        for new, old in parts:
            if held(old):
                more = add(new) or more
        for n in room.children:
            if n.__dict__.get("space") is None and not held(n) and id(n) not in drawn and not isinstance(n, Tracker) and \
                    not any(id(b) in of for b in _below(n)) and _about(n, of):
                of[id(n)] = True
                out.append(n)
                more = True
    return tuple(out)


def _successors(compiler, copies: bool) -> tuple[list, list, set]:
    """What the animations put in the place of what: `(new nodes, old nodes)` of whole objects; `(new nodes, old node)` of each pair
    of a change of shape; and, by id, the nodes that an animation makes to draw it with."""
    from palladion.morph.morphing import Morphing
    from palladion.timeline.shapes import leaf_of

    nodes = lambda h: family_nodes([h], "P.View")  # noqa: E731
    wholes, parts, drawn = [], [], set()
    for it in compiler.items:
        if not hasattr(it, "replaces"):
            continue
        whose = getattr(it, "_takes_place_of", lambda: None)()
        target = getattr(it, "target_mobject", None)
        starts, ends = list(it.replaces()), list(it.introduces_at_end())
        drawn.update(id(n) for new, _ in starts if new is not target for n in nodes(new))
        said = [*starts, *ends, *((h, None) for h in (it.introduces() if whose is not None else ()))]
        for new, old in said:
            if (old := old if whose is None else whose) is not None:  # not of the parts that turn into others alone, which the pairs say
                wholes.append((nodes(new), nodes(old)))
        morph = getattr(it, "_morph", it)
        shape = vars(morph).get("_shape") if isinstance(morph, Morphing) else None
        if shape is None:
            continue
        stays = morph._keeps_source()  # its source, which what the copy turns into takes no place of
        for m in shape.carriers:  # of what draws nothing itself
            drawn.update(map(id, made := nodes(m)))
            wholes.append((made, nodes(morph.target_mobject if stays else m.carries if m.by is not None else morph.mobject)))
        if morph._stays or stays and not copies:
            continue  # the object that changes draws it all: the target, unless what comes from a copy is asked for, or the one that a Transform changes
        parts += [([p.node, *(n for n in (leaf_of(p.target),) if n is not None)], old) for p in shape.pairs
                  if (old := leaf_of(p.source)) is not None]
    return wholes, parts, drawn


__all__ = ["View", "ViewPaint"]
