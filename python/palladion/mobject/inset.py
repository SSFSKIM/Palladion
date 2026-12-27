"""`P.View`: what a camera sees of the scene, as an object (C7; package.fbs View, docs/doperpowers/specs/2026-12-25-views.md).

It is a rectangle painted with a Footage, as a video is, whose source is the scene itself. What it sees is held by handles (`Seeing`)
until the timeline is compiled, since what stands for an object is known then: `place` writes it as the package has it, just before the
2D camera's group is put in (`timeline/view.py`), and gives a view of a part of a drawn picture its frame, a group beside that one."""

from __future__ import annotations

import dataclasses
import math

import numpy as np

from palladion import expr as X
from palladion.core import Footage, Group, ImagePaint, Light, Node, Tracker
from palladion.core.footage import View as Seen
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.paint.videos import Playing, _finite

from .handle import Mobject, family_nodes, is_view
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
    only: tuple | None
    exclude: tuple
    ratio: float
    site: tuple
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

    An object given first says where to look: the view shows what lies in its box, and follows it. One that was never added is not
    drawn and marks the place all the same. An outline without a fill, as this rectangle, is a window: it isn't in the picture itself,
    and the view has its shape, so a `P.Circle` makes a round magnifier. `only=` shows some objects and nothing else, under the
    scene's lamps unless it names one; `exclude=` leaves some out, in place of the window (`exclude=[]`: nothing). A view never shows
    itself, nor what `fix_in_frame()` holds, unless `only=` names it; through a camera of its own it shows no flat drawing but what `only=` names. The scene's effects and finish are
    not in it.

    Without a size it is as large as fits the frame. With `trim`, `speed`, `loop`, `delay` or `time` it shows another moment, as a
    video does, the scene being the file: `P.View(time=8, speed=0)` is the scene as it stood at 8 s, and `inset.animate.set(speed=0)`
    holds the picture that it has then.

    `inset.project(thing)` is where a thing is seen in it, for a line or a word beside it."""

    def __init__(self, through=None, *, camera=None, only=None, exclude=None, width: float | None = None, height: float | None = None,
                 trim=None, speed=None, loop=None, delay=None, time=None, opacity: float = 1, **kwargs):
        from palladion.theme.default import current_theme
        from palladion.three_d.camera import Camera

        window = None
        if isinstance(through, Camera):
            if camera is not None:
                raise TypeError("P.View(camera, camera=...): one camera")
            camera = through
        elif isinstance(through, Mobject):
            window = through
        elif through is not None:
            raise TypeError(f"P.View takes a P.Camera, or an object whose place it shows, not {type(through).__name__}")
        if camera is not None and not isinstance(camera, Camera):
            raise TypeError(f"P.View(camera=): a P.Camera, not {type(camera).__name__}")
        if camera is not None and window is not None:
            raise NotImplementedError("P.View(window, camera=...): a part of what another camera sees is not built yet: bring that camera "
                                      "nearer, or narrow its fov")
        if camera is not None:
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
            if camera is None and window is None and abs(ratio * full[1] / full[0] - 1) > 1e-6:
                raise ValueError("P.View(): the scene's own picture keeps its proportions: give a height or a width. For a part of it, "
                                 "give the part first: P.View(P.Rectangle(...), width=, height=)")
        elif window is not None:
            wide, high = map(float, _at_first((window.width, window.height)))
            if not (wide > 0 and high > 0):
                raise ValueError(f"P.View({window!r}): it has no width or no height: say the view's own, width= and height=, or give a "
                                 "rectangle round it")
            ratio = wide / high
        else:
            ratio = full[0] / full[1]
        if width is None:
            width = height * ratio if height is not None else min(full[0], full[1] * ratio)
        only = None if only is None else _objects(only, "only")
        if only == ():
            raise ValueError("P.View(only=[]) shows nothing")
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self._what, _ANY[0] = "View", True
        says = {"trim": trim, "speed": speed, "loop": loop, "delay": delay, "time": time}
        says = {k: v for k, v in says.items() if v is not None}
        outline = window is not None and _is_outline(window)
        out = (window,) if exclude is None and outline else () if exclude is None else _objects(exclude, "exclude")
        self.seeing = Seeing(camera, window, only, out, ratio, call_site())
        self.playing = Playing.of(TheScene(), self._what, **says)
        if self.playing.loop and trim is None:
            raise ValueError("P.View(loop=): the scene has no end yet: say which seconds of it go round, trim=(2, 4)")
        self.trackers = _Speed(self.playing.speed), _Second(0 if self.playing.time is None else self.playing.time)
        x, y = width / 2, width / ratio / 2
        if outline:
            at = _own_points(window)
            low, high = at.min(0), at.max(0)
            self.set_points((at - (low + high) / 2) * (2 * x / (high[0] - low[0]), 2 * y / (high[1] - low[1]), 0))
        else:
            self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        shown = Footage(view=Seen(), label=repr(self))
        shown.playing, shown.seeing, shown.live = self.playing, self.seeing, not says
        self._shows(ImagePaint(None, footage=shown, type_name="View").add(shown), 2 * x, 2 * y)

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
        high = 1.0  # of the view's frame, in what (x, y) are told in
        if isinstance(of, Mobject) and _flat(of):
            from .world import seen_node

            live = of if is_view(of) else of.live
            p, node = live.get_center(), seen_node(vars(of).get("_real", of))
            a, b, c, d, e, f = (node.read_seen(i, through=shown) for i in range(6))
            x, y, high = a * p[0] + c * p[1] + e, b * p[0] + d * p[1] + f, _full_height()
        elif seeing.camera is not None or seeing.window is None and isinstance(of, (Mobject, Copy)):
            from palladion.three_d.camera import _seen_point

            # What the camera is told on a later line counts too, and the scene's own isn't known yet: `sights` says it in the compile.
            p, high = _seen_point(of), _full_height()
            x, y = (X.lift(ValueTracker(0.0).get_value()) for _ in range(2))
            seeing.sights.append(((x, y), seeing.camera, p))
        elif seeing.window is not None:
            p = as_point(of, "project")
            cx, cy, high = _framed(seeing, seeing.window.live)
            x, y = p[0] - cx, p[1] - cy
        else:
            raise NotImplementedError("project(point): of a view of the scene's own picture, give an object: `inset.project(well)`, or a "
                                      "`P.Dot` that stands there")
        u, v = x / (high * seeing.ratio) + 0.5, y / high + 0.5
        a, b, c, d, e, f = self.node.fill_paint.place
        x, y = a * u + c * v + e, b * u + d * v + f
        world = [self.node.read_world(k) for k in (0, 1, 4, 5, 12, 13)]
        return point([world[0] * x + world[2] * y + world[4], world[1] * x + world[3] * y + world[5], 0.0])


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
    high, by_width = box.height, box.width / seeing.ratio
    if any(map(is_expr, (c[0], c[1], high, by_width))):
        return c[0], c[1], X.maximum(X.maximum(high, by_width), 1e-6)
    return float(c[0]), float(c[1]), max(float(high), float(by_width), 1e-6)


# -- before the scene is handed over ------------------------------------------------------------------------------------
def cameras(scene) -> list:
    """The cameras of the views that the scene holds or its timeline brings, and the scene's own first where they need it."""
    out, seen, own = [], set(), False
    for h in () if not _ANY[0] else [*scene._handles, *scene._timeline_handles()]:
        for m in h.get_family():
            if id(m) in seen or not isinstance(m, View):
                continue
            seen.add(id(m))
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
    return [e for _, shown in windows(scene.core.root) for e in shown if is_expr(e)]


def _where(seeing: Seeing, root: Node):
    """The window as it goes, or where its author left it if it is never on the scene."""
    there = any(_attached(x, root) for x in family_nodes([seeing.window], "P.View"))
    return seeing.window.live if there else seeing.window


def place(scene, compiler) -> list[Group]:
    """Writes what each view on the scene sees, by its nodes. The frames of those that have one."""
    root = scene.core.root
    from palladion.timeline.view import _subtree

    frames, followers = [], compiler.__dict__.get("followers")
    followed = followers.windows if followers is not None else {}  # where another took the place of the window
    own = scene.__dict__.get("_camera_handle")
    for n in views(root):
        s = n.seeing
        v = n.view = Seen()
        high = float(scene.core.frame_size[1])
        if s.camera is not None and s.camera is not own:
            v.camera = s.camera.node
            scene.core.camera = scene.camera.node
        if s.camera is not None or s.window is not None:
            v.size = high * s.ratio, high
        if s.only is not None:
            v.only = _nodes(compiler, s.only, root)
            if not v.only:
                raise DiagnosticError("VIEW_INVALID", "P.View(only=...): nothing of what it is to show is in the scene", *s.site[:2])
            v.lamps = not any(isinstance(x, Light) for n in v.only for x in _subtree(n))
        v.but = _nodes(compiler, s.exclude, root)
        for more in compiler.shapes.not_of(s.exclude, v.but):
            play = more.shape.item
            raise DiagnosticError("VIEW_INVALID", f"P.View(exclude=...): the {type(play).__name__} at {play.site[0]}:{play.site[1]} drew more shapes "
                                  "out of a part that is left out, which belong to the whole and would be left out with it. Leave the whole out, "
                                  "or write ReplacementTransform(x, y) for that change, and leave out the parts of y", *s.site[:2])
        v.but += tuple(p.node for p in compiler.shapes.not_of(s.only or (), v.only or ()))
        if s.window is not None:
            x, y, h = followed.get(id(n)) or _framed(s, _where(s, root))
            k = high / h
            v.frame = Group(type_name=FRAME_TYPE)
            v.frame.site = s.site
            v.frame.scale, v.frame.translation, v.frame.stroke_scale = (k, k, 1.0), (-k * x, -k * y, 0.0), k
            frames.append(v.frame)
    return frames


def _attached(n: Node, root: Node) -> bool:
    while n is not None and n is not root:
        n = n.parent
    return n is root


def _nodes(compiler, handles: tuple, root: Node) -> tuple:
    """The nodes on the scene that stand for `handles`: theirs, those of what takes the place of one of them or draws it meanwhile, and
    of what is made about one. Where a group is replaced of which a part is named, it is what that part turns into. What is made
    from a copy of one is another thing."""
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
    wholes, parts, drawn = _successors(compiler)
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
        for n in root.children:
            if not held(n) and id(n) not in drawn and not isinstance(n, Tracker) and not any(id(b) in of for b in _below(n)) and _about(n, of):
                of[id(n)] = True
                out.append(n)
                more = True
    return tuple(out)


def _successors(compiler) -> tuple[list, list, set]:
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
        if shape.carrier is not None:  # of one that draws nothing itself
            made = nodes(shape.carrier)
            drawn.update(map(id, made))
            wholes.append((made, nodes(morph.target_mobject if stays else morph.mobject)))
        if stays or morph._stays:
            continue  # the object that changes draws it all: the target, or the one that a Transform changes
        parts += [([p.node, *(n for n in (leaf_of(p.target),) if n is not None)], old) for p in shape.pairs
                  if (old := leaf_of(p.source)) is not None]
    return wholes, parts, drawn


__all__ = ["View"]
