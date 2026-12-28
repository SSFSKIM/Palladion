"""How an object stands before the camera (C4): `x.at_distance(40)`, `x.move_to_distance(12)`, `x.at_distance(None)`, and
`x.fix_in_frame()` after a play.

A drawing is flat until it is given a distance. With one it stands in the world, where the scene's camera travels,
focuses and blurs. The package says it by entries on one node (package.fbs `Node.world`): how the node stands, and the
moment whose camera it was laid out for. The camera's arithmetic is the engine's, here as everywhere; what follows a
place on the screen reads it (`Node.read_seen`).

- **What a handle holds**, on itself, so that a group has it too and a copy has its own: `_stands`, how it stands from the
  first frame, and `_distance`, a value like any other (`tracker.ValueTracker`), which `move_to_distance` sets, animates
  or lets follow another.
- **What it was laid out at is what its distance is at the moment it was laid out for:** the record has no other place for
  it. So a copy goes by its original's distance up to the line that made it (`_Was`), and what no play has shown, which
  has no moment before the one it is laid out at, is given its distance by `at_distance` alone.
- **An author counts every distance from where the camera first stood,** and the record from the camera that the entry is
  laid out for. The two differ by how far the camera has come (`came`), which each entry holds.
- **What a line after a play does** is a `Stand` of no length: the next entry, from that moment on, which begins as the
  object is seen then.
- **One layer is one picture**, so it is one node: the object's own, where that is one, else a group that `place` puts
  round the object's nodes when the timeline is compiled, as `timeline/view.py` puts in the view group. With them go what
  replaces one of them, and what is made about one (`in_frame.goes_with`).
- **`place` runs once per compile,** after every clip is written and before the scene's trackers are gathered, so that a
  frame built alone finds the layers too (`core/reach.py`)."""

from __future__ import annotations

import math
from dataclasses import dataclass, field, replace

from palladion import expr as X
from palladion.animation.add import _Say
from palladion.core import Camera as CameraNode
from palladion.core import PLACING, Group, Node, Tracker
from palladion.core import timing as T
from palladion.core.nodes import FormLamp, WorldLayer, outline_exprs
from palladion.expr import Op, call_site
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError, warn_at

from . import at_line, in_frame, planes
from .membership import CARRIER
from .tracker import ValueTracker
from .values import fold, is_expr

WORLD, FLAT, FIXED = "world", "flat", "fixed"  # core.nodes.STANDS
_ANY = [False]  # whether an object of this process stands anywhere but flat: a scene of none pays nothing
_SOON = 1e-4  # seconds: less than a frame
OVER = 1e6  # a z_index over every author's: what is fixed to the frame stands over the picture
_BLENDS = (fb.BlendMode.Normal, fb.BlendMode.Plus, fb.BlendMode.Multiply)
# What a node may change and still hold its place and its shape.
_IN_PLACE = frozenset(("opacity", "layer_opacity", "visible", "z_index", "paint_rank", "paint_order", "world_choice",
                       "fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_scale", "brightness"))


class Glass(Group):
    """Stands for the frame in a value, until `place` knows it. Its `seen` is the map by which whatever holds the value is
    seen, its `scale` and `translation` are the view group's, its `distance` is how far ahead of the camera the frame lies,
    and its `lens_shift` is the camera's. It is in no tree."""

    lens_shift = CameraNode.lens_shift


@dataclass(frozen=True)
class Standing:
    """How an object stands from the first frame: in the world, laid out for the camera of `at` (a point of the timeline
    or seconds; None: the opening one)."""

    at: object
    motion_blur: bool | None
    site: tuple
    came: float = 0.0  # how far the camera has come by then
    from_there: bool = False  # its distances are counted from where the camera is then (`seen_at`)
    inherited: bool = False  # a copy's of a part, from the whole that its original is a part of


@dataclass(frozen=True, eq=False)
class _Was:
    """What a copy's distance was before the line that made it: its original's."""

    tracker: ValueTracker
    before: _Was | None  # the original's own, where it is a copy too
    line: object  # the point of the timeline
    value: object  # what it was at the line


class BehindCameraWarning(UserWarning):
    """Something is put behind the camera by its number (`LAYER_BEHIND`): `code`, and the message."""

    def __init__(self, code: str, message: str):
        self.code, self.text = code, message
        super().__init__(code, message)  # the args rebuild it

    def __str__(self) -> str:
        return f"{self.code}: {self.text}"


def _refuse(message: str, site=None, code: str = "LAYER_UNSUPPORTED", fix: str | None = None) -> None:
    raise DiagnosticError(code, message, *(call_site() if site is None else site)[:2], fix=fix)


_said = planes.named


# -- what an author says ---------------------------------------------------------------------------
def _distance(value, what: str):
    v = fold(value)
    if is_expr(v):
        return v
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) or v <= 0:
        raise ValueError(f"{what}: a distance from the camera is a number above 0, in units, or a value that changes, not "
                         f"{value!r}; what is flat is at 20")
    return float(v)


def _drawing(h, method: str) -> None:
    from .style import drawn, is_solid

    solid = next((m for m in drawn(h) if is_solid(m) or m.node.in_space or m.node.embedding in (
        Node.EMBEDDINGS["planar_in_world"], Node.EMBEDDINGS["curve_3d"])), None)
    if solid is not None:
        raise NotImplementedError(f"{method}(...): {solid!r} is a thing of the 3D world and stands there by its place: move it, "
                                  "`x.move_to((x, y, z))`. A distance is for flat drawings")


def _whole(h, method: str) -> None:
    """Refuses to have a part of what stands at a distance stand by itself."""
    if (of := _holder(h)) is not None:
        raise ValueError(f"{method}(...): {h!r} is a part of {of!r}, which stands before the camera as one picture at one distance: "
                         "call it on the whole, or give the parts a distance each and the whole none")


def _holder(h):
    """The group or object above `h` that was given a way of standing, or None."""
    if not _ANY[0]:
        return None
    seen, stack = set(), [h]
    while stack:
        for ref in vars(stack.pop()).get("_parents", {}).values():
            if (up := ref()) is None or id(up) in seen:
                continue
            if up.__dict__.get("_stands") is not None or "_restood" in up.__dict__:
                return up
            seen.add(id(up))
            stack.append(up)
    return None


def stands_by(h):
    """What says how `h` stands before the camera: that, or what it is a part of; None where nothing does."""
    return h if h.__dict__.get("_stands") is not None or "_restood" in h.__dict__ else _holder(h)


def _come(scene) -> float | None:
    """How far the camera has come forward by this line since the first frame, or None where the script does not know."""
    if at_line.script() is None:
        return 0.0
    came, by_frame = scene.camera._come(), zoomed(scene)
    return None if came is None or by_frame is None else came + by_frame


def zoomed(scene) -> float | None:
    """How much of that is by `camera.frame`."""
    from palladion.timeline.view import frame_height, frame_of

    if at_line.script() is None:
        return 0.0
    try:
        return scene.camera._plane() * (frame_of(scene)[1] - scene.camera.frame.height) / frame_height(scene)
    except DiagnosticError:
        return None


def _came_to(scene, distance, method: str) -> float:
    """How far the camera has come at this line, where something is given `distance`, which must be ahead of it."""
    came = _come(scene)
    if came is None:
        _refuse(f"{method}(...): a distance is counted from where the camera first stood, and how far it has come at this line the "
                "script does not know: it follows a value, or a move of it went on after another had set its place. With "
                "`seen_at=`, a moment, the distance is counted from where the camera is then")
    if abs(came) < 1e-9:
        return 0.0
    if not is_expr(distance) and distance <= came:
        raise ValueError(f"{method}({distance:g}) puts it behind the camera, which has come {came:g} units forward by this line: a "
                         f"distance is counted from where the camera first stood. {came + 20:g} is 20 units ahead of it now")
    return came


def _told_behind(h, distance) -> None:
    """Warns of a number that puts `h` behind the camera."""
    stands = h.__dict__.get("_stands")
    if (state := at_line.script()) is None or is_expr(distance) or (
            stands is not None and stands.from_there and "_restood" not in h.__dict__):
        return
    came = _come(state._scene())
    if came is not None and distance <= came:
        told_behind(f"move_to_distance({distance:g}) goes", came, call_site())


def told_behind(what: str, came: float, site) -> None:
    warn_at(BehindCameraWarning(
        "LAYER_BEHIND", f"{what} behind the camera, which has come {came:g} units forward by then: a distance is counted from "
        f"where the camera first stood. {came + 2:g} is 2 units ahead of it there"), *site[:2])


def at_distance(h, distance, seen_at=None, motion_blur=None, **leaning):
    from palladion.timeline.animation import _point

    from .handle import guard_family, is_view

    if any(v is not None for v in leaning.values()):
        if distance is not ... or seen_at is not None:
            raise TypeError("at_distance(...): one distance is an upright card; two edges, a height or a ground are a plane, which is laid out for "
                            "the first camera: say one of the two")
        return planes.seen_on_plane(h, leaning, motion_blur)
    if distance is ...:
        raise TypeError("at_distance(40): how far ahead of the camera it stands; or None, flat again; or a plane, by left= and right=, bottom= "
                        "and top=, below=, above= or on=")
    if is_view(h):
        raise NotImplementedError("`.animate.at_distance(...)`: at_distance says where an object is laid out, which it looks the "
                                  "same after. To move it nearer or farther, write `.animate.move_to_distance(d)`; to take it out "
                                  "of the world, `x.at_distance(None)` on a line of its own after a play, or P.Do(x.at_distance, "
                                  "None) in one")
    if distance is None:
        _only_none(seen_at, motion_blur)
        return make_flat(h, "at_distance")
    distance = _distance(distance, "at_distance(...)")
    if motion_blur is not None and not isinstance(motion_blur, bool):
        raise TypeError(f"at_distance(motion_blur={motion_blur!r}): True blurs the layer as it or the camera moves, False keeps it sharp")
    came, from_there = 0.0, seen_at is not None
    if from_there:
        seen_at = _point(seen_at, h, "at_distance(seen_at=...)")
        if getattr(seen_at, "later", 0) or getattr(seen_at, "phrase", None) is not None:
            raise NotImplementedError("at_distance(seen_at=...): the start or the end of an action, or seconds, not a moment beside "
                                      "one or a word: write the `.start` or the `.end` of what plays there")
    _drawing(h, "at_distance")
    guard_family(h)
    _whole(h, "at_distance")
    if seen_at is None and (state := at_line.script()) is not None:  # made after a play: laid out for the camera there
        came = _came_to(state._scene(), distance, "at_distance")
        seen_at = state._scene()._plays[-1].end
    _ANY[0] = True
    in_frame.release(h)
    h._stands = Standing(seen_at, motion_blur, call_site(), came, from_there)
    h.__dict__.pop("_on_plane", None)
    _forget(h)
    if h.__dict__.get("_distance") is None:
        h._distance = ValueTracker(distance)
    else:
        h._distance.set_value(distance)
    if not from_there and (state := at_line.script()) is not None and not at_line.is_shadow(h):
        from . import sides

        for item in sides.taken(h, True, distance, came):  # the camera as it stands at this line
            state._scene()._at_line(item)
    return h


def _only_none(seen_at, motion_blur) -> None:
    if seen_at is not None or motion_blur is not None:
        raise TypeError("at_distance(None): a thing with no distance is flat, and has no seen_at and no motion_blur")


def move_to_distance(h, distance):
    from .handle import is_view

    v = _distance(distance, "move_to_distance(...)")
    _refuse_slide(h)
    tracker = h.__dict__.get("_distance")
    if tracker is None or _is_flat(h):
        if at_line.is_shadow(h):
            return h
        _whole(h, "move_to_distance")
        within = next((m for m in h.get_family()[1:] if m.__dict__.get("_distance") is not None), None)
        raise ValueError(f"move_to_distance({distance!r}): {h!r} is flat, and stands at no distance to move from: say where it is "
                         "laid out first, `x.at_distance(20)`" + (
                             f". {within!r} in it has a distance of its own: move that one" if within is not None else ""))
    if is_view(h):
        _told_behind(h, v)
        h._vs.view(tracker).set_value(v)
        return h
    at_line.stop(h)
    if not at_line.is_shadow(h) and h.__dict__.get("_was") is None:
        said = "..." if is_expr(v) else f"{v:g}"
        raise ValueError(f"move_to_distance({said}) of what no play has shown: it stands where it is laid out as it first shows. Write "
                         f"x.at_distance({said}) for that place, or move it by a play: "
                         f"`scene.play(x.animate.move_to_distance({said}))`")
    tracker.set_value(v)
    return h


def _refuse_slide(h) -> None:
    said = planes.of(h)
    if said is not None and said.how != "card":
        raise NotImplementedError(f"move_to_distance(...) of {h!r}, which " + (
            "stands on a ground: it walks there by `x.animate.stand_on(ground, at=(x, y))`" if said.how == "stands" else
            "lies on a plane: that stays where it is, and the drawing moves in it, `x.animate.shift(...)`"))


def make_flat(h, method: str):
    """What has no distance, and is not fixed to the frame: before a play shows it."""
    from .handle import guard_family, is_view

    if is_view(h):
        raise NotImplementedError(f"`.animate.{method}()`: an object goes back into the picture at a moment, where it is seen then: "
                                  f"write x.{method}() on a line of its own after a play, or P.Do(x.{method}) in one")
    guard_family(h)
    _whole(h, method)
    _fixed_only(h, method)
    in_frame.release(h)
    for m in h.get_family():
        if "_stands" in m.__dict__:
            m._stands = None
        m.__dict__.pop("_on_plane", None)
        _forget(m)
    return h


def _fixed_only(h, method: str) -> None:
    if method == "unfix_from_frame" and _outermost(h) and not _is_flat(h):
        raise ValueError(f"unfix_from_frame(): {h!r} is not fixed to the frame, and stands at a distance: to take it out of the "
                         "world, write x.at_distance(None)")


def _forget(h) -> None:
    """What `h` was a copy of says nothing any more of how it stands."""
    for name in ("_restood", "_was", "_copy_of"):
        h.__dict__.pop(name, None)


def copied(handle, memo: dict) -> None:
    """After an author's copy of `handle`: the copy stands as the original does. It is laid out at the same moment, and at a
    line after a play begins at the distance the original has there, and has its own from this line on. A copy of a part of
    what stands at a distance stands as the whole does."""
    if not _ANY[0]:
        return
    state = at_line.script()
    line = None if state is None else state._scene()._plays[-1].end

    def goes_on(m, new) -> None:
        if state is not None and not (m._stands is not None and _same_point(m._stands.at, line)):
            new._was = _Was(m._distance, m.__dict__.get("_was"), line, new._distance.base)

    held = False
    for m in handle.get_family():
        new = memo.get(id(m))
        if new is None or new is m:
            continue
        held = held or m.__dict__.get("_stands") is not None or "_restood" in m.__dict__
        planes.copied(new, memo)
        if state is not None and "_restood" in m.__dict__:
            _forget(new)
            new._stands, new._copy_of = None, (repr(m), call_site())
        elif (tracker := m.__dict__.get("_distance")) is not None and new.__dict__.get("_distance") is not tracker:
            goes_on(m, new)
    new = memo.get(id(handle))
    if held or new is None or new is handle or (whole := _holder(handle)) is None or whole.__dict__.get("_stands") is None:
        return
    if "_restood" in whole.__dict__:
        new._copy_of = repr(whole), call_site()
        return
    new._stands = replace(whole._stands, inherited=True)
    if planes.of(whole) is not None:
        planes.part_of(whole, new)
    if whole._distance is not None:
        new._distance = ValueTracker((whole._distance if state is None else state.state(whole._distance)).base)
        goes_on(whole, new)


class Stand(_Say):
    """From here on `mobject` stands so, where and as large as it is seen at this moment."""

    def __init__(self, mobject, stands: str, motion_blur: bool | None = None, came: float = 0.0, distance=None):
        super().__init__(mobject)
        self.stands, self.motion_blur, self.came, self.distance = stands, motion_blur, came, distance
        self.known = at_line.script() is not None  # whether `came` is the camera's at this line
        self.anchor = _middle(mobject)

    def emit(self, compiler, interval) -> None:
        compiler.stood_at.append((self, interval))


def _line(stands: str, method: str):
    """The item of a line after a play, by the method it stands for."""
    def item(h, distance=..., seen_at=None, motion_blur=None, **leaning):
        from palladion.timeline.animation import Parallel

        from . import sides

        if any(v is not None for v in leaning.values()):
            _too_late("at_distance(left=, right=, ...)")(h)
        if stands == WORLD and distance is ...:
            raise TypeError(f"{method}(40): how far ahead of the camera it stands; or None, flat again")
        _whole(h, method)
        _ANY[0] = True
        if stands != WORLD or distance is None:
            _fixed_only(h, method)
            if stands == WORLD:
                _only_none(seen_at, motion_blur)
            alone = [] if stands == FIXED else _outermost(h)
            to = FLAT if stands == WORLD else stands
            for m in alone or [h]:
                m.__dict__["_restood"] = to
            items = [*(Stand(m, to) for m in alone or [h]), *sides.taken(h, False)]
            return items[0] if len(items) == 1 else Parallel(*items)
        if planes.of(h) is not None:
            raise NotImplementedError(f"{method}(...) after a play: {h!r} is on a plane or a ground, and comes off it only into the picture, "
                                      "`x.at_distance(None)`")
        distance = _distance(distance, f"{method}(...)")
        if seen_at is not None:
            raise ValueError(f"{method}(..., seen_at=...): {h!r} is on the film already and is laid out for the camera of this line, "
                             "so that it does not jump. seen_at is for one that no play has shown")
        _drawing(h, method)
        state = at_line.script()
        stand = Stand(h, WORLD, motion_blur, 0.0 if state is None else _came_to(state._scene(), distance, method), distance)
        h.__dict__["_restood"] = WORLD
        kept = sides.taken(h, True, distance, stand.came)
        if (tracker := h.__dict__.get("_distance")) is None:
            h._distance = ValueTracker(distance)
            return Parallel(stand, *kept) if kept else stand
        return Parallel(at_line.change(tracker, "set_value", (distance,)), stand, *kept)

    return item


def _outermost(h) -> list:
    """`h`, or the outermost parts of it, where they were given a way of standing."""
    if h.__dict__.get("_stands") is not None or "_restood" in h.__dict__:
        return [h]
    return [x for m in h.submobjects for x in _outermost(m)]


def _is_flat(h) -> bool:
    """Whether `h` stands nowhere in the world as far as the script has come."""
    return h.__dict__.get("_restood", WORLD if h.__dict__.get("_stands") is not None else FLAT) != WORLD


def _move(h, distance):
    _refuse_slide(h)
    if h.__dict__.get("_distance") is None or _is_flat(h):
        return move_to_distance(h, distance)  # refuses
    distance = _distance(distance, "move_to_distance(...)")
    _told_behind(h, distance)
    return at_line.change(h._distance, "set_value", (distance,))


def _too_late(word: str):
    def item(h, *args, **kwargs):
        raise NotImplementedError(f"{word}(...) after a play: {h!r} is on the film already, and lies where it does from its first frame on. Say it "
                                  "before a play shows it")

    return item


LINES = {"at_distance": _line(WORLD, "at_distance"), "lay_flat": _too_late("lay_flat"), "lay_on": _too_late("lay_on"), "stand_on": planes.line,
         "fix_in_frame": _line(FIXED, "fix_in_frame"), "unfix_from_frame": _line(FLAT, "unfix_from_frame"),
         "move_to_distance": _move}


def _middle(h) -> tuple | None:
    """The middle of `h` as two numbers, as the script stands here, or None where it is not known here."""
    from palladion.three_d.facing import starts

    try:
        middle = h.get_center()[:2]
        at = starts(middle)
        if at is None:  # it goes by where another object is
            at = starts(_followed(middle))
    except (DiagnosticError, NotImplementedError, TypeError, ValueError):
        return None
    return None if at is None or not all(map(math.isfinite, at)) else tuple(at)


def _followed(values) -> list:
    """`values`, with where another object stands or ends made what says so of that: the place of a label is known that keeps beside a dot."""
    from palladion.mobject.membership import _is_root
    from palladion.mobject.plain_reads import _box_component
    from palladion.timeline.settled import _world

    state, found = at_line.script(), []

    def leaf(e):
        r = e.owner if e.op == Op.Read else None
        if r is None or r.captured or r.channel not in ("world", "anchor_box", "points_box") or r.frame is not None and not _is_root(r.frame):
            return None
        whose = getattr(r, "group", None)
        if whose is not None and whose.node is None:
            whose = next((m for m in whose.get_family() if m.node is r.node), None)
        if (whose := whose or getattr(r.node, "_palladion_owner", None)) is None:
            return None
        if state is not None:
            whose = state.answer(whose, "get_center") or whose
        found.append(e)
        return X.lift(_world(whose, r.component) if r.channel == "world" else _box_component(whose, r.channel, r.component))

    for _ in range(16):  # what it follows may follow another
        found.clear()
        values = X.replace_leaves([X.lift(v) for v in values], leaf)
        if not found:
            break
    return list(map(fold, values))


# -- the values that follow a place on the screen ----------------------------------------------------
def glass(scene) -> Glass:
    got = scene.__dict__.get("_glass")
    if got is None:
        got = scene._glass = Glass()
    return got


def in_use() -> bool:
    """Whether something of this process stands anywhere but flat."""
    return _ANY[0]


def note_sight(scene, values: tuple, by, *, whole: bool = False, rolled=0.0) -> None:
    """`values`, where a point of the world is seen by a camera whose frame stands still; `by()` gives them for one whose
    frame moves, and is asked in the compile where it does, or where something stands at a distance. `whole`: they are for
    such a one already. `rolled`: the camera's roll that they are for; the lines after may say another."""
    scene.__dict__.setdefault("_sights", []).append((values, by, whole, rolled))


def note_turn(h, values: tuple, by) -> None:
    """`values`, read of `h` where it stands upright; `by()` gives them for one that is turned in the world, as a line that comes later
    may do: the compile asks."""
    h.__dict__.setdefault("_read_upright", []).append((h, values, by))


_PANE = Glass()  # any scene's, for what is asked of a drawing alone
_ASKED = [False]


def on_plane(h) -> bool:
    """Whether it, or what it is a part of, is on a plane or turned as one."""
    return planes.of(h) is not None or (whole := _holder(h)) is not None and planes.of(whole) is not None


def on_glass(scene, x, y) -> tuple:
    """Where in the layout a thing stands that is seen at the frame's point `(x, y)`, for whatever holds the value. `scene` None:
    whichever it is in."""
    if scene is None:
        _ASKED[0] = True
    a, b, c, d, e, f = ((_PANE if scene is None else glass(scene)).read_seen(i) for i in range(6))
    x, y, det = x - e, y - f, a * d - b * c
    return (d * x - c * y) / det, (a * y - b * x) / det


def seen_node(h) -> Node:
    """The node whose place on the screen is `h`'s."""
    from .handle import family_nodes

    if h.node is not None:
        return h.node
    nodes = family_nodes([h], "camera")
    if not nodes:
        raise ValueError(f"{h!r} draws nothing, so it is seen nowhere")
    return nodes[0]


# -- in the compile ----------------------------------------------------------------------------------
@dataclass(eq=False)
class _Layer:
    """One object that stands somewhere, as this compile finds it."""

    handle: object
    steps: list = field(default_factory=list)  # (Stand, interval), in the order of the script
    nodes: list = field(default_factory=list)  # the outermost ones, in paint order
    fixed: bool = False  # fixed to the frame from the start
    node: Node | None = None  # the one that has the entries
    laid: planes.Laid | None = None  # of one on a plane or on a ground

    @property
    def first(self) -> Standing | None:
        return self.handle.__dict__.get("_stands")

    @property
    def tracker(self):
        return self.handle.__dict__.get("_distance")

    @property
    def site(self) -> tuple:
        return self.first.site if self.first is not None else self.steps[0][0].site if self.steps else ("<unknown>", 0)

    def alike(self, other) -> bool:
        """Whether both are seen alike all through."""
        a, b = self.first, other.first
        if (plan := planes.in_one_plan(self.handle, other.handle)) is not None:
            return plan and not self.steps and not other.steps
        return (a is not None and b is not None and not self.steps and not other.steps and _laid_alike(self, other)
                and not self.tracker.node.clips() and not other.tracker.node.clips()
                and _still(self.tracker.base) and self.tracker.base == other.tracker.base)


def _same_point(a, b) -> bool:
    if a is None or b is None or isinstance(a, (int, float)) or isinstance(b, (int, float)):
        return a is b or type(a) is type(b) and a == b
    return a.item is b.item and a.which == b.which


def _laid_alike(x, y) -> bool:
    """Whether both were laid out at one moment and at one distance."""
    if (plan := planes.in_one_plan(x.handle, y.handle)) is not None:
        return plan
    a, b = (_laid_by(z.handle) for z in (x, y))
    return _same_point(x.first.at, y.first.at) and x.first.came == y.first.came and (
        a is b or not a.node.clips() and not b.node.clips() and _still(a.base) and a.base == b.base)


def _laid_by(h) -> ValueTracker:
    """What says the distance that `h` was laid out at: its own, or that of the first of those it is a copy of."""
    tracker, was = h._distance, h.__dict__.get("_was")
    while was is not None:
        tracker, was = was.tracker, was.before
    return tracker


def _still(v) -> bool:
    return not is_expr(fold(v))


def wanted(scene) -> bool:
    """Whether something of the scene stands in the world, so that it needs a camera."""
    from .membership import everything  # asked before the equations' pages are bound

    return _ANY[0] and (any(isinstance(it, Stand) and it.stands == WORLD for it in scene._timeline_items()) or any(
        isinstance(h.__dict__.get("_stands"), Standing) for h in everything([*scene._handles, *scene._timeline_handles()])))


def place(compiler) -> None:
    """Puts the entries into the scene's tree (the module's docstring)."""
    from . import inset, stage
    from .membership import reachable

    scene = compiler.s
    layers = _layers(compiler) if _ANY[0] else []
    camera = scene.__dict__.get("_camera_handle")
    cameras = {id(c): c for c in (camera, *(n.seeing.camera for n in inset.views(scene.core.root))) if c is not None and stage.of(c) is None}.values()
    for x in reachable([*scene._handles, *scene._timeline_handles()]):
        for c in x._cameras() if isinstance(x, stage.Stage) else ():
            c._without_layers(x.node)
    if not layers:
        for c in cameras:
            c._without_layers(scene.core.root)
        _see(compiler, {}, camera)
        return
    root = scene.core.root
    by_node = _belonging(compiler, layers, root)
    _refuse_lost(_handles(compiler), by_node, root, compiler.__dict__.get("_kept_off", ()))
    world = [x for x in layers if x.first is not None or any(s.stands == WORLD for s, _ in x.steps)]
    if world:
        _refuse_3d(root, world[0])
    moves = _camera_moves(scene, camera)
    shapes = compiler.__dict__.get("shapes")
    made = (lambda n: n) if shapes is None else shapes.made  # what an instant reads of a thing, a copy of it kept off stage
    _refuse_out_of_another(root, by_node, made)
    _refuse_apart(root, by_node, moves, made)
    _refuse_ordered(compiler, root, by_node)
    _refuse_at_once(compiler, layers)
    laid = planes.Planes(scene)
    for x in layers:
        _write(compiler, x, moves, laid)
    _on_grounds(compiler, layers)
    compiler.__dict__["_world_layers"] = {id(x.node): x for x in layers if x.node is not None and x.node.world}  # for the light between them
    _refuse_across(root, layers)
    for c in () if world else cameras:
        c._without_layers(root)
    _see(compiler, {id(x.node): x for x in layers if x.node is not None and x.node.world}, camera)


def _handles(compiler) -> list:
    return [*(compiler.__dict__.get("_reached") or compiler._declaring_handles()), *compiler.__dict__.get("_lamps_there", ())]


def _layers(compiler) -> list:
    out, by = [], {}
    for h in _handles(compiler):
        if isinstance(h.__dict__.get("_stands"), Standing) and id(h) not in by:  # a camera's own `_stands` is where that is
            out.append(by.setdefault(id(h), _Layer(h)))
    for item, interval in compiler.stood_at:
        h = item.mobject
        if id(h) not in by:
            out.append(by.setdefault(id(h), _Layer(h)))
        by[id(h)].steps.append((item, interval))
    return out


def _belonging(compiler, layers: list, root: Node) -> dict:
    """Finds each layer's nodes. Gives the layer of each node that is an outermost one of a layer, by id."""
    from .handle import family_nodes

    of: dict = {}
    off = compiler.__dict__.get("_kept_off", ())

    def join(x, n) -> None:
        other = of.setdefault(id(n), x)
        if other is not x:
            _refuse(f"{_said(x.handle)} and {_said(other.handle)}, which are given a distance each, share {_name(n)}, and an "
                    "object is at one distance. Give the group one, or its parts each their own", x.site)
        x.nodes.append(n)

    for x in sorted(layers, key=lambda x: x.first is not None and x.first.inherited):
        nodes = [_with_what_carries(n) for n in (*family_nodes([x.handle], "at_distance"), *compiler.shapes.carriers([x.handle]))
                 if _shown(n, root, off) and not isinstance(n, Tracker)]
        if x.first is not None and x.first.inherited and any(_layer_of(n, of) is not None for n in nodes):
            layers.remove(x)  # a copy of a part, put into what has a distance: a part again
            continue
        ids = set(map(id, nodes))
        for n in nodes:
            if not any(id(a) in ids for a in _above(n)):
                join(x, n)
    for x in layers:
        for n in x.nodes:
            holder = next((of[id(a)] for a in _above(n) if id(a) in of), None)
            if holder is not None:
                _refuse(f"{_said(x.handle)} is given a distance and is a part of {_said(holder.handle)}, which has one: a layer is one "
                        "picture at one distance. Take the part out of it, or give it none", x.site)
    # What takes the place of one of them, and what draws it meanwhile, and what is made about it.
    pairs = [(new, old) for it in compiler.items for f in ("replaces", "introduces_at_end") if hasattr(it, f)
             for new, old in getattr(it, f)() if old is not None]
    moved, empty = True, {id(x.handle): x for x in layers if not x.nodes}
    while moved:
        moved = False
        for new, old in pairs:
            x = next((l for n in family_nodes([old], "at_distance") if (l := _layer_of(n, of)) is not None), empty.get(id(old)))
            if x is None:
                continue
            for n in family_nodes([new], "at_distance"):
                if _shown(n, root, off) and _layer_of(n, of) is None and not any(id(p) in of for p in _below(n)):
                    join(x, n)
                    moved = True
        for n in root.children:
            if id(n) not in off and _layer_of(n, of) is None and not isinstance(n, Tracker) and n.type_name != "Mark" and (x := _about(n, of)) is not None:
                join(x, n)
                moved = True
    _refuse_turned(compiler, layers, of, pairs)
    _marks(root, of)
    for x in layers:
        held = [n for n in x.nodes if in_frame.is_held(n)]
        if held and x.first is None:
            x.fixed = True
            for n in held:  # an entry says it now
                in_frame.unmark(n)
    order = {id(n): i for i, n in enumerate(_preorder(root))}
    for x in layers:
        x.nodes.sort(key=lambda n: order[id(n)])
    return of


def _with_what_carries(n: Node) -> Node:
    """`n`, or the node of the compile's own by which it goes along with something (`timeline.carried`)."""
    while hasattr(n.parent, CARRIER):
        n = n.parent
    return n


def _about(top: Node, of: dict):
    """The layer of what `top` was made about, all of it, or of what casts it (a shadow, a glow)."""
    for n in _below(top):
        for way in n.__dict__.get(in_frame._WITH, ()):
            got = [next((l for s in nodes if (l := _layer_of(s, of)) is not None), None) for nodes in way]
            if got and got[0] is not None and all(x is got[0] for x in got):
                return got[0]
        paint = getattr(n, "fill_paint", None)
        source = getattr(getattr(paint, "node", None), "source", None)
        if isinstance(source, Node) and (x := _layer_of(source, of)) is not None:
            return x
    return None


def _refuse_turned(compiler, layers: list, of: dict, pairs: list) -> None:
    """Refuses what turns into something that stands elsewhere before the camera: the shape would be drawn where the one
    stands, and show where the other does from the next frame on."""
    from .handle import Mobject, family_nodes

    by = {id(x.handle): x for x in layers}
    pairs = [(new, old) for new, old in pairs if type(old) is not Mobject]  # not of what draws a morph

    def standing(h):
        return next((l for n in family_nodes([h], "at_distance") if (l := _layer_of(n, of)) is not None), by.get(id(h)))

    def refuse(old, new, site) -> None:
        _refuse(f"{_said(old)} turns into {_said(new)}, and the two stand differently before the camera, so that the shape would jump "
                "as the change ends. Give what it turns into no distance: it takes the place of the one before it, and "
                "`at_distance(...)` or `move_to_distance(...)` after the change says where it goes from there", site)

    for new, old in pairs:
        if (y := standing(new)) is not None and (x := standing(old)) is not y and not (
                x is not None and _seen_alike(x, y.handle, True)):
            refuse(old, new, y.site)
    for it in compiler.items:
        target, old = getattr(it, "target_mobject", None), getattr(it, "mobjects", ())
        if target is None or not old or any(new is target for new, _ in pairs) or not isinstance(target, Mobject):
            continue
        y = target if target.__dict__.get("_stands") is not None else _holder(target)
        if y is None or y.__dict__.get("_stands") is None:
            continue
        x = standing(old[0]) or by.get(id(old[0]))
        if x is None or not _seen_alike(x, y, False):
            refuse(old[0], target, getattr(it, "site", None) or y._stands.site)


def _seen_alike(x: _Layer, h, shown: bool) -> bool:
    """Whether `h`, which takes the shape that `x` has, is seen as that is: from then on (`shown`), or, where it only
    lends its shape, as far as its author said."""
    if h is x.handle:
        return True
    y = _Layer(h)
    if x.first is None or x.steps or not _laid_alike(x, y):
        return False
    if planes.of(h) is not None:
        return True
    begins, was, clips = h._distance.base, h.__dict__.get("_was"), x.tracker.node.clips()
    ends = clips[-1].end if clips else x.tracker.base
    ends = fold(ends[0]) if isinstance(ends, tuple) else ends
    if not _still(begins) or not _still(ends):
        return begins is ends
    return begins == ends or not shown and (begins == x.tracker.base or was is not None and begins == was.value)


def _refuse_at_once(compiler, layers: list) -> None:
    """Refuses to have a thing moved at the very moment it is laid out for: its size says where it was laid out, and there
    would be no moment at which it stands there."""
    item_of = {id(iv): it for it in compiler.items if (iv := compiler.intervals.get(id(it))) is not None}
    for x in layers:
        if x.first is None or x.tracker is None:
            continue
        for c in x.tracker.node.clips():
            if _instant(compiler, c) and (it := item_of.get(id(c.interval))) is not None and _still_then(compiler, x.first.at, it):
                _refuse(f"{_said(x.handle)} is moved to another distance at the moment it is laid out for, and it looks as it is laid out "
                        "at that moment: write x.at_distance(...) with the distance it is to begin at, or have it walk there by "
                        "a play", c.site)


def _still_then(compiler, at, item) -> bool:
    """Whether no time passes between the moment `at` and `item`."""
    from palladion.timeline.order import length

    kids = compiler._root_children()[0]
    where = {id(k): i for i, k in enumerate(kids)}
    last = where.get(id(compiler.root_child(item)))
    if at is None:
        first = 0
    elif hasattr(at, "item"):
        first = where.get(id(compiler.root_child(at.item)))
        first = None if first is None else first + (at.which == "end")
    else:
        return False
    return None not in (first, last) and first <= last and all(
        length(k, compiler.core.frame) == 0 for k in kids[first:last]) and _opens(kids[last], item, compiler)


def _opens(play, item, compiler) -> bool:
    """Whether `item`, which is in `play` or is it, begins as that does."""
    from palladion.timeline.animation import Sequential, held
    from palladion.timeline.order import length

    if play is item:
        return True
    inner = held(play)
    if isinstance(play, Sequential):
        inner = inner[:next((i for i, x in enumerate(inner) if length(x, compiler.core.frame) != 0), len(inner)) + 1]
    return any(_opens(x, item, compiler) for x in inner)


def _refuse_lost(handles: list, of: dict, root: Node, off) -> None:
    from .handle import family_nodes

    for h in handles:
        if (made := h.__dict__.get("_copy_of")) is not None and any(
                _shown(n, root, off) and _layer_of(n, of) is None for n in family_nodes([h], "at_distance")):
            _refuse(f"{_said(h)} is a copy of {made[0]}, whose place before the camera a line after a play had changed, and does not "
                    "take that place over. Say where the copy stands: copy.at_distance(20), copy.fix_in_frame() or "
                    "copy.at_distance(None)", made[1])


def _refuse_3d(root: Node, x: _Layer) -> None:
    from palladion.timeline.view import in_world

    found = in_world(root, cameras=False)
    if found is not None:
        _refuse(f"{_said(x.handle)} stands at a distance, and the scene holds {found[1]}, {_name(found[0])}: drawn layers and 3D in one "
                "space are not built yet. Put the 3D into a scene of its own, or leave the drawing flat, over the 3D", x.site)


def _camera_moves(scene, camera) -> bool:
    """Whether anything is seen elsewhere at one moment than at another."""
    view = scene.__dict__.get("_view")
    nodes = ([] if view is None else [view]) + ([] if camera is None else [camera.node, *(t.node for t in camera._moving())])
    return any(n.clips() or any(any(is_expr(fold(c)) for c in (v if isinstance(v, tuple) else (v,)))
                                for v in n.stated_properties().values()) for n in nodes if n is not (camera and camera.node))


def _refuse_out_of_another(root: Node, of: dict, made) -> None:
    """Refuses to have an object come out of one that is seen elsewhere than the layout has it (`TransformFromCopy`)."""
    for n in _preorder(root):
        for d in getattr(n, "drawings", ()) if made(n) is n else ():
            if (source := d.source.node) is None:
                continue
            its, mine = _layer_of(made(source), of), _layer_of(n, of)
            if its is mine or None not in (its, mine) and (its.alike(mine) or _seen_alike(its, mine.handle, True)):
                continue
            _refuse(f"{_name(n)} takes its shape from {_name(made(source))}, and the two stand differently before the camera, so that "
                    "the shape would not begin where the one is seen. Give both the same distance, or show the second "
                    "one by itself, `FadeIn`", d.site or (its or mine).site)


def _refuse_apart(root: Node, of: dict, moves: bool, made) -> None:
    """Refuses what goes on every frame by where a thing stands in the layout, and is seen as another than that is."""
    from palladion.expr.containers import expressions

    if not moves and not any(x.steps or x.tracker is not None and x.tracker.node.clips() or planes.of(x.handle) is not None for x in of.values()):
        return
    for n in _preorder(root):
        if n is root or isinstance(n, (Tracker, CameraNode)) or n.type_name in in_frame._OWN or made(n) is not n:
            continue
        if any(isinstance(c, FormLamp) for c in n.children):
            continue  # a lamp is seen nowhere, and lights by where it lies in the layout (package.fbs ReadChannel.PlaceIn)
        mine = _layer_of(n, of)
        values = [v for k, v in n.stated_properties().items() if k in PLACING]
        values += [v for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children", "world")]
        values += outline_exprs(n)
        values += [(c.start, c.end, c.expr) for c in n.clips() if c.prop.name in PLACING]
        for root_of in expressions(values, []):
            reads = [e.owner for e in X.leaves(root_of) if e.op == Op.Read]
            seen = {id(_layer_of(made(r.node), of)) for r in reads if r.channel == "seen"}
            for r in reads:
                if r.channel not in in_frame._SPATIAL:
                    continue
                its = _layer_of(made(r.node), of)
                if its is mine or id(its) in seen or its is not None and mine is not None and its.alike(mine):
                    continue
                if its is None and mine is None:
                    continue
                far = its or mine
                what = f"{_name(r.node)}, which stands at a distance, " if its is not None else f"{_name(r.node)} "
                _refuse(f"{_name(n)} is placed on every frame by where {what}stands in the layout, and the two are seen apart as "
                        "soon as the camera or one of them moves. To follow where a thing is seen, place it by "
                        "`scene.camera.project(thing)`; to go with it, give both to one group and that group the distance",
                        n.site if n.site[1] > 0 else far.site)


def ways(compiler) -> tuple[dict, list, dict]:
    """How each object that stands anywhere but flat does as the film begins, `id(handle) -> (how, how far off, None where
    that is no number)`, and what changes it, `(edge, (handle, 0 for the one or 1 for the other, the value from there on))`;
    and whose each node is, `id(node) -> id(handle)`: for the walk that says who lies beside whom (`timeline/named_order.py`)."""
    from palladion.timeline.presence import _Event

    from .handle import family_nodes

    if not _ANY[0]:
        return {}, [], {}
    order = {id(item): k for item, _, _, k, _ in compiler.__dict__.get("presence_items", ())}
    now, changes, whose = {}, [], {}

    def number(v):
        v = fold(v[0] if isinstance(v, tuple) else v)
        return None if v is None or is_expr(v) else float(v)

    for x in _layers(compiler):
        h, clips = x.handle, () if x.tracker is None else x.tracker.node.clips("value")
        whose.update((id(n), id(h)) for n in family_nodes([h], "at_distance"))
        now[id(h)] = FLAT if x.first is None else WORLD, None if x.tracker is None else number(x.tracker.base)

        def at(iv, which: str, k: int, value, item=None) -> None:
            item = item or compiler.item_of[id(iv)]
            changes.append((_Event(0.0, iv, which, item, order.get(id(item), 0)), (h, k, value)))

        for item, interval in x.steps:
            at(interval, "start", 0, item.stands, item)
        for c in clips:
            if not _instant(compiler, c):
                at(c.interval, "start", 1, None)
            at(c.interval, "start" if _instant(compiler, c) else "end", 1, None if c.expr else number(c.end))
    return now, changes, whose


def _refuse_ordered(compiler, root: Node, of: dict) -> None:
    """Refuses a place in the drawing order beside something of another layer where, for a time that it holds, the script
    has one of them stand in the world and the other not, or at another distance. Where a distance follows a value, the
    frame itself says it (cpp/eval frame_layers.cpp)."""
    def at_first(n: Node) -> list:
        """Of an order that no script said, but the node: as the film opens."""
        k = n.base("paint_order") if n.order_by else 0.0
        return [] if is_expr(k) or not k else [(*n.order_by[int(k) - 1], n.site if n.site[1] > 0 else None, [ways(compiler)[0]])]

    for n in _preorder(root):
        for o, behind, line, held in n.__dict__["_ordered_while"] if "_ordered_while" in n.__dict__ else at_first(n):
            mine, its = _layer_of(n, of), _layer_of(o, of)
            if mine is its and mine is not None:
                continue
            inside = [x for y in (n, o) for m in _below(y) if (x := of.get(id(m))) is not None and x is not mine and x is not its]
            for stands in held:
                (a, far), (b, off) = (stands.get(id(x.handle), (FLAT, None)) if x is not None else (FLAT, None) for x in (mine, its))
                within = next((x for x in inside if stands.get(id(x.handle), (FLAT,))[0] == WORLD), None)
                if within is None and (WORLD not in (a, b) or a == b and (far == off or None in (far, off))):
                    continue
                said = f"{_said(within.handle)} in one of them stands at a distance" if within is not None else \
                    f"for a time the one stands {far:g} from the camera and the other {off:g}" if a == b else \
                    f"for a time only {_said((mine if a == WORLD else its).handle)} stands at a distance"
                _refuse(f"{_name(n)} is drawn {'behind' if behind else 'in front of'} {_name(o)} by its set_order, and {said}: there the "
                        "nearer covers the farther, and no order by name holds.", line,
                        fix="Give both one distance, and it holds. Or end it before that, `x.set_order()`, or take it out, and give the "
                            "one that is to cover the other the smaller distance.")


def _beside_one(node: Node, x: _Layer) -> None:
    """What the nodes of a layer lie beside by name is what `node`, put round them, lies beside, and what lies beside one of
    them lies beside it."""
    nodes, inside = [n for n in x.nodes if n.type_name != "Mark"], set(map(id, _below(node)))
    out = [n for n in nodes if any(id(o) not in inside for o, _ in n.order_by)]
    if out:
        first = out[0]
        if len(out) < len(nodes) or any(n.__dict__["_ordered_steps"] != first.__dict__["_ordered_steps"] for n in out):
            _refuse(f"{_name(first)} is a part of {_said(x.handle)}, which stands before the camera as one picture in one place, and has "
                    "a place of its own by its set_order.", next(iter(first.__dict__["_ordered_at"].values())),
                    fix="Say the order of the whole.")
        node.order_by, node.__dict__["_ordered_at"] = first.order_by, first.__dict__["_ordered_at"]
        first.give(node, ("paint_order",))
        for n in x.nodes:
            if any(id(o) not in inside for o, _ in n.order_by):
                n.give(Group(), ("paint_order",))
                n.order_by = ()
    beside, top = bool(out), nodes[0]
    while top.parent is not None:
        top = top.parent
    for m in _preorder(top):
        if id(m) in inside or not any(id(o) in inside for o, _ in m.order_by):
            continue
        lines = m.__dict__.get("_ordered_at", {})
        for o, behind in m.order_by:
            if id(o) in inside and o is not nodes[0 if behind else -1]:
                _refuse(_among(m, o, behind, x), lines.get(id(o)), fix=_AMONG)
        m.order_by = tuple((node if id(o) in inside else o, behind) for o, behind in m.order_by)
        lines.update({id(node): lines[id(n)] for n in nodes if id(n) in lines})
        beside = True
    if beside:  # it is there while one of them is (`_marks`)
        node.visible = X.where(_any_of([X.lift(_visible(n)) > .5 for n in nodes]), 1.0, 0.0) if len(nodes) > 1 else _visible(nodes[0])


def _among(n: Node, o: Node, behind: bool, x: _Layer) -> str:
    return (f"{_name(n)} is drawn {'behind' if behind else 'in front of'} {_name(_marked(o))} by its set_order, and that is a part of "
            f"{_said(x.handle)}, which stands before the camera as one picture: nothing from outside lies among its parts.")


_AMONG = "Name the whole of it, or have the one that is ordered stand there with it, as a part of it."


def _marked(n: Node) -> Node:
    """Whose place `n` is, where it is a mark beside another (`timeline/named_order.py`)."""
    return n.__dict__[in_frame._WITH][0][0][0] if n.type_name == "Mark" else n


def _visible(n: Node):
    """Whether `n` is there, as a value."""
    return n.read("visible") if n.clips("visible") or is_expr(fold(n.base("visible"))) else n.base("visible")


def _marks_beside(x: _Layer, node: Node) -> list:
    """The marks next to the nodes of a layer that are not in it."""
    ids = set(map(id, x.nodes))
    return [c for c in node.parent.children if c.type_name == "Mark" and id(c) not in ids and id(_marked(c)) in ids]


def _marks(root: Node, of: dict) -> None:
    """A mark beside what is in a layer lies in it too where those that lie beside the mark do, and else next to it. It is
    there while that is: a frame refuses to have two beside one another that stand apart, of those that are there."""
    marks = [n for n in _preorder(root) if n.type_name == "Mark"]
    users: dict = {}
    for n in _preorder(root) if marks else ():
        for o, _ in n.order_by:
            users.setdefault(id(o), []).append(n)

    def whose(mark: Node) -> set:
        return set().union(*(whose(n) if n.type_name == "Mark" else {_layer_of(n, of)} for n in users.get(id(mark), ())))

    for mark in marks:
        mark.visible = _visible(h := _marked(mark))
        x = of.get(id(h))
        if x is not None and whose(mark) == {x}:
            of[id(mark)] = x
            x.nodes.append(mark)


def _refuse_across(root: Node, layers: list) -> None:
    """Refuses a place by name between what a layer holds and what it does not."""
    by = {id(x.node): x for x in layers if x.node is not None and x.node.world}

    def holder(n: Node):
        return next((by[id(a)] for a in _above(n) if id(a) in by), None)

    for n in _preorder(root) if by else ():
        for o, behind in n.order_by:
            line = n.__dict__.get("_ordered_at", {}).get(id(o))
            if (x := holder(o)) is not holder(n) and x is not None:
                _refuse(_among(n, o, behind, x), line, fix=_AMONG)
            if (x := holder(n)) is not holder(o):
                _refuse(f"{_name(n)} is a part of {_said(x.handle)}, which stands before the camera as one picture, and is drawn "
                        f"{'behind' if behind else 'in front of'} {_name(_marked(o))}, which is not in it, by its set_order.",
                        line, fix="Say the order of the whole, or put both into it.")


def _on_grounds(compiler, layers: list) -> None:
    """Names the ground of each that is on one, now that all have their nodes."""
    holder = {id(x.handle): x for x in layers}
    by = {k: x.node for k, x in holder.items()}
    for x in layers:
        if x.laid is None or x.laid.on is None or x.node is None:
            continue
        ground = by.get(id(x.laid.on))
        if ground is None or not ground.world:
            _refuse(f"{_said(x.handle)} is on {_said(x.laid.on)}, which is nowhere in the scene: add that too, `scene.add(...)`; hidden, it is a ground "
                    "as well", x.site)
        off = next((k for k, (s, _) in enumerate(holder[id(x.laid.on)].steps) if s.stands != WORLD), None) if x.laid.lies else None
        if off is not None:
            gone = holder[id(x.laid.on)].steps[off][0]
            if not any(s.stands != WORLD and _at_once(compiler, gone, s) for s, _ in x.steps):
                _refuse(f"{_said(x.laid.on)} goes back into the picture here, and {_said(x.handle)} still lies on it: take that off too, before this line, or "
                        "fade the ground out in its place, `P.FadeOut(...)`", gone.site)
        first, *later = x.node.world
        x.node.world = (replace(first, on=ground, lies=x.laid.lies), *later)


def _write(compiler, x: _Layer, moves: bool, laid: planes.Planes) -> None:
    core = compiler.core
    if (said := planes.of(x.handle)) is not None and x.first is not None and x.nodes:
        x.laid = laid.laid(x.handle, said)
    entries, cames, choices = [], [], []  # how far the camera has come at each; and (which entry, the interval at whose start it begins, the line)
    middle = _middle(x.handle) if x.nodes else None
    blurs = _blurs(compiler, x)
    motion_blur = None

    def entry(stands, at, as_seen, anchor, came=0.0):
        if anchor is None and moves and stands == WORLD and _turns(compiler.s):
            _refuse(f"{_said(x.handle)} stands at a distance under a camera that turns, by its middle, and the script does not know "
                    "where that is: place it by numbers (`x.move_to((x, y, 0))`) before it is given the distance", x.site)
        cames.append(came)
        entries.append(WorldLayer(at, stands, as_seen, stands == WORLD and (blurs if motion_blur is None else motion_blur),
                                  anchor or (0.0, 0.0)))

    if x.first is not None:
        motion_blur = x.first.motion_blur
        entry(WORLD, _moment(compiler, x.first), False, middle if x.laid is None else x.laid.anchor, x.first.came)
        if x.laid is not None:
            entries[0] = replace(entries[0], plane=x.laid.plane)
        now = 1
    elif x.fixed:
        entry(FIXED, T.SCENE_START, False, middle)
        now = 1
    else:
        now = 0
    first = now
    for i, (item, interval) in enumerate(x.steps):
        motion_blur = motion_blur if item.motion_blur is None else item.motion_blur
        if i + 1 < len(x.steps) and _at_once(compiler, item, x.steps[i + 1][0]):
            continue  # another line follows it at the same moment
        if item.stands == FLAT and not entries:
            continue  # flat already
        entry(item.stands, interval.start, bool(entries) or item.stands != WORLD, x.laid.anchor if x.laid is not None else item.anchor or middle,
              _came_by(compiler, item, moves) if item.stands == WORLD else cames[-1] if cames else 0.0)
        choices.append((len(entries), interval, item.site))
    if not entries or not x.nodes:
        return
    node = x.node = _one_node(compiler, x, entries)
    node.world = tuple(entries)
    if x.laid is not None:
        if x.laid.shift is not None:
            (node.translation, node.scale), node.stroke_scale = ((*x.laid.shift, 0.0), (x.laid.size, x.laid.size, 1.0)), x.laid.size
        if x.laid.distance is not None:
            node.distance = x.laid.distance
        if x.laid.turn is not None:
            node.plane_turn = x.laid.turn
    if first:
        node.world_choice = float(first)
    for k, interval, site in choices:
        node.tween("world_choice", to=float(k), start=float(now), during=interval, site=site)
        now = k
    if x.tracker is not None:
        came, up = cames[0], X.const(cames[0])
        for k, c in enumerate(cames[1:], 2):
            if c != cames[k - 2]:
                came, up = None, X.where(node.read("world_choice") >= float(k), c, up)
        value = _through(x.tracker, x.handle.__dict__.get("_was"))
        node.distance = value - up if came is None else value - came if came else value
    marks = _marks_beside(x, node)
    for mark in marks:  # as what they stand beside: an order by name holds between what stands alike
        mark.world, mark.world_choice, mark.distance = node.world, node.base("world_choice"), node.distance
        for c in node.clips("world_choice"):
            mark.tween("world_choice", to=c.end, start=c.start, during=c.interval, site=c.site)
    if node not in x.nodes:  # it stands among the others where the first of its parts does
        top = x.nodes[0]
        fixed = [k for k, e in enumerate(entries, 1) if e.stands == FIXED]
        z = top.base("z_index") if not top.clips("z_index") else top.read("z_index")
        if fixed:
            up = X.where(_any_of([X.eq(node.read("world_choice"), float(k)) for k in fixed]), OVER, 0.0)
            z = z + up
        node.z_index = z
        node.paint_rank = top.base("paint_rank") if not top.clips("paint_rank") else top.read("paint_rank")
        _beside_one(node, x)
        kids = node.parent.children
        for mark in marks:
            before = kids.index(mark) < kids.index(node)
            kids.remove(mark)
            kids.insert(kids.index(node) + (not before), mark)
            mark.z_index, mark.paint_rank = node.z_index, node.paint_rank
    core.enroll(node)


def _value(tracker):
    """What a tracker holds: a number where nothing changes it."""
    value = tracker.base
    return value if _still(value) and not tracker.node.clips() else tracker.node.read("value")


def _through(tracker, was: _Was | None):
    """A distance as it goes: a copy's is the original's up to the line that made it."""
    value = _value(tracker)
    if was is None:
        return value
    before = _through(was.tracker, was.before)
    if not is_expr(before) and before == tracker.base:
        return value
    return X.where(X.time(since=was.line) < -_SOON, before, value)


def _came_by(compiler, item: Stand, moves: bool) -> float:
    """How far the camera has come where `item` is, if the script knew it as it was written."""
    from palladion.plot.camera import CameraFrame
    from palladion.three_d.camera import Camera

    if not moves:
        return 0.0
    kids = compiler._root_children()[0]
    mine = compiler.root_child(item)
    at = next((i for i, k in enumerate(kids) if k is mine), len(kids) - 1)

    def moves_it(it) -> bool:
        return isinstance(getattr(it, "_view", None), Camera) or isinstance(getattr(it, "frame", None), CameraFrame) or any(
            map(moves_it, (*getattr(it, "items", ()), *getattr(it, "animations", ()))))

    if any(map(moves_it, kids[at if item.known else 0:at + 1])):
        site = kids[at].__dict__.get("_play_site") or getattr(kids[at], "site", None) or item.site
        said = f"at_distance({'...' if is_expr(item.distance) else format(item.distance, 'g')})"
        _refuse(f"{said} of {_said(item.mobject)} in the play at {site[0].rsplit('/', 1)[-1]}:{site[1]}, which also moves the camera: a "
                "distance is counted from where the camera first stood, and how far it has come amid the play the script does not "
                f"know. Write `x.{said}` on a line of its own, before that play or after it", item.site)
    return item.came


def _any_of(conditions: list):
    out = conditions[0]
    for c in conditions[1:]:
        out = X.logical_or(out, c)
    return out


def _moment(compiler, first: Standing):
    if first.at is None:
        return T.SCENE_START
    if isinstance(first.at, (int, float)) or not hasattr(first.at, "item"):
        return compiler.cue(f"t={first.at}", T.to_flicks(first.at), first.site).point
    try:
        return compiler.instant(first.at)[0]
    except ValueError as e:
        raise DiagnosticError("LAYER_INVALID", f"at_distance(seen_at=...): {e}", *first.site[:2]) from None


def _at_once(compiler, a, b) -> bool:
    """Whether nothing takes time between two items; so it is, too, where `b` comes before `a`."""
    from palladion.timeline.order import length

    kids = compiler._root_children()[0]
    where = [next((i for i, k in enumerate(kids) if k is compiler.root_child(it)), None) for it in (a, b)]
    return None not in where and all(length(k, compiler.core.frame) == 0 for k in kids[where[0]:where[1] + 1])


def _one_node(compiler, x: _Layer, entries: list) -> Node:
    """The node of the layer: its one node, or a group put round all of them."""
    nodes = x.nodes
    parents = {id(n.parent): n.parent for n in nodes}
    for n in nodes:
        for a in _above(n):
            if a.isolate or a.blend != fb.BlendMode.Normal or a.group_part != fb.Part.Content or any(
                    c.group_part not in (fb.Part.Content, fb.Part.Source) for c in a.children):  # a source isn't drawn there: the window of a lamp
                _refuse(f"{_said(x.handle)} is given a distance inside {_name(a)}, which is drawn as one picture and stands at one "
                        "distance: give the whole of it the distance, or take this part out", x.site)
    alone = not any(e.stands == FIXED for e in entries)
    if len(nodes) == 1 and alone:
        if nodes[0].blend not in _BLENDS:
            _refuse(f"{_said(x.handle)} stands at a distance and has a blend that its layer cannot have: layers in the world lie on "
                    'one another normally, add their light (blend="plus") or darken (blend="multiply")', x.site)
        if x.laid is None or x.laid.shift is None:
            return nodes[0]
    parent, = parents.values() if len(parents) == 1 else (None,)
    if parent is None or parent is not compiler.core.root and type(parent) is not Group:
        _refuse(f"{_said(x.handle)} is given a distance, and its parts are placed by different owners, or by a layout: give the "
                "whole they are in the distance", x.site)
    node = Group(type_name="AtDistance")
    node.site = x.site
    if len(nodes) == 1 and alone:  # it is the whole that lies on what is behind it, and that shines
        node.blend, nodes[0].blend = nodes[0].blend, fb.BlendMode.Normal
        nodes[0].give(node, ("brightness",))
    at = min(next(i for i, c in enumerate(parent.children) if c is n) for n in nodes)
    ids = set(map(id, nodes))
    rest = [c for c in parent.children if id(c) not in ids]
    at -= sum(1 for c in parent.children[:at] if id(c) in ids)
    compiler.core.enroll(node)
    for n in nodes:
        n.parent = node
    node.children[:] = nodes
    node.parent = parent
    parent.children[:] = [*rest[:at], node, *rest[at:]]
    return node


def _blurs(compiler, x: _Layer) -> bool:
    """Whether an open shutter smears the layer unless its author says otherwise: it is scenery, which nothing but the
    camera moves. A figure that moves or changes shape by itself stays sharp."""
    from palladion.expr.containers import expressions

    for t in (*(() if x.tracker is None else (x.tracker,)), *planes.companions(x.handle)):
        if not _still(t.base) or any(not _instant(compiler, c) for c in t.node.clips()):
            return False
    for top in x.nodes:
        for n in _below(top):
            if getattr(n, "drawings", ()):
                return False
            if any(c.prop.name not in _IN_PLACE and not _instant(compiler, c) for c in n.clips()):
                return False
            values = [v for k, v in n.stated_properties().items() if k not in _IN_PLACE]
            values += [v for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children", "world")]
            if any(e.has_time for e in expressions(values, [])):
                return False
    return True


def _instant(compiler, clip) -> bool:
    return id(clip.interval) in compiler.instant_ivs


def _turns(scene) -> bool:
    camera = scene.__dict__.get("_camera_handle")
    return camera is not None and any(t.node.clips() or not _still(t.base) for t in camera._turning())


# -- what values read of the frame ---------------------------------------------------------------------
def _see(compiler, of: dict, camera) -> None:
    """Gives each value that reads the frame (`Glass`) what the frame is to the node that holds it, and has a point of the
    world seen through a frame that moves (`note_sight`)."""
    from palladion.timeline.presence import _reads_in_scene
    from palladion.timeline.view import moved, replace_reads

    from . import inset

    scene = compiler.s
    view = scene.__dict__.get("_view")
    still = not moved(view)
    known = {}
    shifted = camera is not None and "lens_shift" in camera.node.stated_properties()
    for values, by, whole, rolled in scene.__dict__.get("_sights", ()):
        now = 0.0 if camera is None else camera._looks_by()
        if not whole and (of or not still or shifted) or now is not rolled and (is_expr(now) or now != rolled):
            known.update((id(v), X.lift(w)) for v, w in zip(values, by(), strict=True) if is_expr(v))
    known.update(inset.sights(scene))
    compiler.extra_exprs.extend(inset.frames(scene))
    for x in of.values():
        if x.laid is not None and x.laid.plane != "upright":
            known.update((id(v), X.lift(w)) for m in x.handle.get_family() for h, values, by in m.__dict__.get("_read_upright", ()) if h is m
                         for v, w in zip(values, by(), strict=True))
    pane = scene.__dict__.get("_glass")
    if pane is None and not known and not _ASKED[0]:
        return
    ahead = float(CameraNode.frame_distance if camera is None else camera.node.frame_distance)
    flat = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0, ahead, 0.0, 0.0, 1.0)

    def as_laid_out(n: Node) -> bool:
        """Whether `n` is seen just where the layout has it, all through."""
        return (still or in_frame.is_held(n)) and not any(id(a) in of for a in (n, *_above(n)))

    def of_node(n: Node):
        def leaf(e):
            if e.op != Op.Read or not isinstance(e.owner.node, Glass) and e.owner.channel != "seen":
                return None
            r = e.owner
            if r.channel == "seen" and r.frame is not None:  # through a view's camera, which the engine knows
                return None
            if r.channel == "seen":
                by = n if isinstance(r.node, Glass) else r.node
                if (spot := by.__dict__.get("_spot")) is not None and not _attached(by, scene.core.root):
                    _refuse(f"point_at(...) of {spot[0]!r}, which is nowhere in the scene: add it, `scene.add(...)`", spot[1])
                if isinstance(by, Tracker) and not still:  # a value goes by the picture, as what is flat does
                    k = r.component
                    if k > 6:
                        return X.const(flat[k])
                    return view.read("scale", 0) if k in (0, 3) else view.read("translation", k - 4) if k > 3 else X.const(0.0)
                return X.const(flat[r.component]) if as_laid_out(by) else by.read_seen(r.component, captured=r.captured)
            if r.property == Node.distance.pid:
                return X.const(ahead)
            if r.property == CameraNode.lens_shift.pid:
                return camera.node.read("lens_shift", r.component, captured=r.captured) if shifted else X.const(0.0)
            name = "scale" if r.property == Node.scale.pid else "translation"
            if still:
                return X.const(1.0 if name == "scale" else 0.0)
            return view.read(name, r.component, captured=r.captured)

        return leaf

    tops, seen = [scene.core.root], {id(scene.core.root)}
    for top in tops:  # and the values these read, which are not on the scene yet
        replace_reads(top, of_node=of_node, known=known)
        for r in _reads_in_scene(top, compiler.extra_exprs if top is scene.core.root else ()):
            if isinstance(r.node, Tracker) and not _attached(r.node, scene.core.root):
                n = next((a for a in _above(r.node) if a.parent is None), r.node)
                if id(n) not in seen:
                    seen.add(id(n))
                    tops.append(n)


# -- the tree --------------------------------------------------------------------------------------------
def _above(n: Node):
    n = n.parent
    while n is not None:
        yield n
        n = n.parent


def _below(n: Node) -> list:
    return _preorder(n)


def _preorder(n: Node) -> list:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(reversed(x.children))
    return out


def _attached(n: Node, root: Node) -> bool:
    return any(a is root for a in _above(n))


def _shown(n: Node, root: Node, off) -> bool:
    """Whether it is of the picture, and not kept `off` only for what another one takes its shape from."""
    return _attached(n, root) and not (off and any(id(a) in off for a in (n, *_above(n))))


def _layer_of(n: Node, of: dict):
    while n is not None:
        if id(n) in of:
            return of[id(n)]
        n = n.parent
    return None


def _name(n: Node) -> str:
    return in_frame._name(n)


__all__ = ["BehindCameraWarning", "Stand", "at_distance", "glass", "make_flat", "move_to_distance", "on_glass", "place", "seen_node", "wanted"]
