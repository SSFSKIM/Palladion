"""How an object stands before the camera (C4): `x.at_distance(40)`, `x.move_to_distance(12)`, `x.make_flat()`, and
`x.fix_in_frame()` after a play.

A drawing is flat until it is given a distance. With one it stands in the world, where the scene's camera travels,
focuses and blurs. The package says it by entries on one node (package.fbs `Node.world`): how the node stands, and the
moment whose camera it was laid out for. The camera's arithmetic is the engine's, here as everywhere; what follows a
place on the screen reads it (`Node.read_seen`).

- **What a handle holds**, on itself, so that a group has it too and a copy has its own: `_stands`, how it stands from the
  first frame, and `_distance`, a value like any other (`tracker.ValueTracker`), which `move_to_distance` sets, animates
  or lets follow another.
- **What a line after a play does** is a `Stand` of no length: the next entry, from that moment on, which begins as the
  object is seen then.
- **One layer is one picture**, so it is one node: the object's own, where that is one, else a group that `place` puts
  round the object's nodes when the timeline is compiled, as `timeline/view.py` puts in the view group. With them go what
  replaces one of them, what draws a morph of one, and what is made about one (`in_frame.goes_with`).
- **`place` runs once per compile,** after every clip is written and before the scene's trackers are gathered, so that a
  frame built alone finds the layers too (`core/reach.py`)."""

from __future__ import annotations

import math
from dataclasses import dataclass, field

from palladion import expr as X
from palladion.animation.add import _Say
from palladion.core import Camera as CameraNode
from palladion.core import Group, Morph, Node, Tracker
from palladion.core import timing as T
from palladion.core.nodes import WorldLayer
from palladion.expr import Op, call_site
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError

from . import at_line, in_frame
from .tracker import ValueTracker
from .values import fold, is_expr

WORLD, FLAT, FIXED = "world", "flat", "fixed"  # core.nodes.STANDS
_ANY = [False]  # whether an object of this process stands anywhere but flat: a scene of none pays nothing
_SOON = 1e-4  # seconds: less than a frame
_OVER = 1e6  # a z_index over every author's: what is fixed to the frame stands over the picture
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
    shutter: bool | None
    site: tuple


def _refuse(message: str, site=None, code: str = "LAYER_UNSUPPORTED") -> None:
    raise DiagnosticError(code, message, *(call_site() if site is None else site)[:2])


def _said(h) -> str:
    return repr(h)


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

    solid = next((m for m in drawn(h) if is_solid(m) or m.node.embedding in (
        Node.EMBEDDINGS["planar_in_world"], Node.EMBEDDINGS["curve_3d"])), None)
    if solid is not None:
        raise NotImplementedError(f"{method}(...): {solid!r} is a thing of the 3D world and stands there by its place: move it, "
                                  "`x.move_to((x, y, z))`. A distance is for flat drawings")


def at_distance(h, distance, seen_at=None, shutter=None, bottom=None, top=None):
    from palladion.timeline.animation import _point

    from .handle import guard_family, is_view

    if is_view(h):
        raise NotImplementedError("`.animate.at_distance(...)`: at_distance says where an object is laid out, which it looks the "
                                  "same after. To move it nearer or farther, write `.animate.move_to_distance(d)`")
    if bottom is not None or top is not None:
        raise NotImplementedError("at_distance(bottom=..., top=...): a layer that leans, as a floor does, is not built yet. Lay the "
                                  "floor out as a few strips, each at a distance of its own, the farthest first")
    if distance is None:
        raise ValueError("at_distance(None): to make an object flat again write x.make_flat()")
    distance = _distance(distance, "at_distance(...)")
    if shutter is not None and not isinstance(shutter, bool):
        raise TypeError(f"at_distance(shutter={shutter!r}): True blurs the layer as it or the camera moves, False keeps it sharp")
    if seen_at is not None:
        seen_at = _point(seen_at, h, "at_distance(seen_at=...)")
        if getattr(seen_at, "later", 0) or getattr(seen_at, "phrase", None) is not None:
            raise NotImplementedError("at_distance(seen_at=...): the start or the end of an action, or seconds, not a moment beside "
                                      "one or a word: write the `.start` or the `.end` of what plays there")
    _drawing(h, "at_distance")
    guard_family(h)
    _ANY[0] = True
    in_frame.release(h)
    if seen_at is None and (state := at_line.script()) is not None:  # made after a play: laid out for the camera there
        seen_at = state._scene()._plays[-1].end
    h._stands = Standing(seen_at, shutter, call_site())
    _forget(h)
    if h.__dict__.get("_distance") is None:
        h._distance = ValueTracker(distance)
    else:
        h._distance.set_value(distance)
    return h


def move_to_distance(h, distance):
    from .handle import is_view

    v = _distance(distance, "move_to_distance(...)")
    tracker = h.__dict__.get("_distance")
    if tracker is None:
        if at_line.is_shadow(h):
            return h
        within = next((m for m in h.get_family()[1:] if m.__dict__.get("_distance") is not None), None)
        raise ValueError(f"move_to_distance({distance!r}): {h!r} is flat, and stands at no distance to move from: say where it is "
                         "laid out first, `x.at_distance(20)`" + (
                             f". {within!r} in it has a distance of its own: move that one" if within is not None else ""))
    if is_view(h):
        h._vs.view(tracker).set_value(v)
        return h
    at_line.stop(h)
    if not is_expr(v) and not at_line.is_shadow(h) and at_line.script() is None:
        raise ValueError(f"move_to_distance({distance!r}) before the first play: from the first frame on an object stands where it "
                         f"is laid out. Write x.at_distance({distance!r}) for that place, or move it by a play: "
                         f"`scene.play(x.animate.move_to_distance({distance!r}))`")
    tracker.set_value(v)
    return h


def make_flat(h):
    from .handle import guard_family, is_view

    if is_view(h):
        raise NotImplementedError("`.animate.make_flat()`: an object becomes flat at a moment, where it is seen then: write "
                                  "x.make_flat() on a line of its own after a play, or P.Do(x.make_flat) in one")
    guard_family(h)
    in_frame.release(h)
    h._stands = None
    _forget(h)
    return h


def _forget(h) -> None:
    """What `h` was a copy of says nothing any more of how it stands."""
    for name in ("_restood", "_as_it_was", "_copy_of"):
        h.__dict__.pop(name, None)


def copied(handle, memo: dict) -> None:
    """After an author's copy of `handle` at a line after a play: the copy stands as the original does there. It is laid out
    at the same moment, at the distance the original has at that moment, and has its own from this line on."""
    if not _ANY[0] or (state := at_line.script()) is None:
        return
    for m in handle.get_family():
        new = memo.get(id(m))
        if new is None or new is m:
            continue
        if "_restood" in m.__dict__:
            _forget(new)
            new._stands, new._copy_of = None, (repr(m), call_site())
        elif (tracker := m.__dict__.get("_distance")) is not None and new.__dict__.get("_distance") is not tracker:
            new._as_it_was = tracker, state._scene()._plays[-1].end


class Stand(_Say):
    """From here on `mobject` stands so, where and as large as it is seen at this moment."""

    def __init__(self, mobject, stands: str, shutter: bool | None = None):
        super().__init__(mobject)
        self.stands, self.shutter = stands, shutter
        self.anchor = _middle(mobject)

    def emit(self, compiler, interval) -> None:
        compiler.stood_at.append((self, interval))


def _line(stands: str, method: str):
    """The item of a line after a play, by the method it stands for."""
    def item(h, distance=None, seen_at=None, shutter=None, **leaning):
        from palladion.timeline.animation import Parallel

        _ANY[0] = h.__dict__["_restood"] = True
        if stands != WORLD:
            return Stand(h, stands)
        distance = _distance(distance, f"{method}(...)")
        if seen_at is not None:
            raise ValueError(f"{method}(..., seen_at=...): {h!r} is on the film already and is laid out for the camera of this line, "
                             "so that it does not jump. seen_at is for one that no play has shown")
        _drawing(h, method)
        stand = Stand(h, WORLD, shutter)
        if (tracker := h.__dict__.get("_distance")) is None:
            h._distance = ValueTracker(distance)
            return stand
        return Parallel(at_line.change(tracker, "set_value", (distance,)), stand)

    return item


def _move(h, distance):
    if h.__dict__.get("_distance") is None:
        return move_to_distance(h, distance)  # refuses
    return at_line.change(h._distance, "set_value", (_distance(distance, "move_to_distance(...)"),))


LINES = {"at_distance": _line(WORLD, "at_distance"), "make_flat": _line(FLAT, "make_flat"),
         "fix_in_frame": _line(FIXED, "fix_in_frame"), "unfix_from_frame": _line(FLAT, "unfix_from_frame"),
         "move_to_distance": _move}


def _middle(h) -> tuple | None:
    """The middle of `h` as two numbers, as the script stands here, or None where it is not known here."""
    from palladion.three_d.facing import starts

    try:
        at = starts(h.get_center()[:2])
    except (DiagnosticError, NotImplementedError, TypeError, ValueError):
        return None
    return None if at is None or not all(map(math.isfinite, at)) else tuple(at)


# -- the values that follow a place on the screen ----------------------------------------------------
def glass(scene) -> Glass:
    got = scene.__dict__.get("_glass")
    if got is None:
        got = scene._glass = Glass()
    return got


def in_use() -> bool:
    """Whether something of this process stands anywhere but flat."""
    return _ANY[0]


def note_sight(scene, values: tuple, whole) -> None:
    """`values`, where a point of the world is seen by a camera whose frame stands still; `whole()` gives them for one
    whose frame moves, and is asked in the compile where it does, or where something stands at a distance."""
    scene.__dict__.setdefault("_sights", []).append((values, whole))


def on_glass(scene, x, y) -> tuple:
    """Where in the layout a thing stands that is seen at the frame's point `(x, y)`, for whatever holds the value."""
    a, b, c, d, e, f = (glass(scene).read_seen(i) for i in range(6))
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
        return (a is not None and b is not None and not self.steps and not other.steps and _same_point(a.at, b.at)
                and not self.tracker.node.clips() and not other.tracker.node.clips()
                and _still(self.tracker.base) and self.tracker.base == other.tracker.base)


def _same_point(a, b) -> bool:
    if a is None or b is None or isinstance(a, (int, float)) or isinstance(b, (int, float)):
        return a is b or type(a) is type(b) and a == b
    return a.item is b.item and a.which == b.which


def _still(v) -> bool:
    return not is_expr(fold(v))


def wanted(scene) -> bool:
    """Whether something of the scene stands in the world, so that it needs a camera."""
    from .membership import reachable

    return _ANY[0] and (any(isinstance(it, Stand) and it.stands == WORLD for it in scene._timeline_items()) or any(
        h.__dict__.get("_stands") is not None for h in reachable([*scene._handles, *scene._timeline_handles()])))


def place(compiler) -> None:
    """Puts the entries into the scene's tree (the module's docstring)."""
    scene = compiler.s
    layers = _layers(compiler) if _ANY[0] else []
    camera = scene.__dict__.get("_camera_handle")
    if not layers:
        if camera is not None:
            camera._without_layers(scene.core.root)
        _see(compiler, {}, camera)
        return
    root = scene.core.root
    by_node = _belonging(compiler, layers, root)
    _refuse_lost(_handles(compiler), by_node, root)
    world = [x for x in layers if x.first is not None or any(s.stands == WORLD for s, _ in x.steps)]
    if world:
        _refuse_3d(root, world[0])
    moves = _camera_moves(scene, camera)
    _refuse_apart(root, by_node, moves)
    for x in layers:
        _write(compiler, x, moves)
    if not world and camera is not None:
        camera._without_layers(root)
    _see(compiler, {id(x.node): x for x in layers if x.node is not None and x.node.world}, camera)


def _handles(compiler) -> list:
    return compiler.__dict__.get("_reached") or compiler._declaring_handles()


def _layers(compiler) -> list:
    out, by = [], {}
    for h in _handles(compiler):
        if h.__dict__.get("_stands") is not None and id(h) not in by:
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

    def join(x, n) -> None:
        other = of.setdefault(id(n), x)
        if other is not x:
            _refuse(f"{_said(x.handle)} and {_said(other.handle)}, which are given a distance each, share {_name(n)}, and an "
                    "object is at one distance. Give the group one, or its parts each their own", x.site)
        x.nodes.append(n)

    for x in layers:
        nodes = [n for n in family_nodes([x.handle], "at_distance") if _attached(n, root) and not isinstance(n, Tracker)]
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
    moved = True
    while moved:
        moved = False
        for new, old in pairs:
            x = next((l for n in family_nodes([old], "at_distance") if (l := _layer_of(n, of)) is not None), None)
            if x is None:
                continue
            for n in family_nodes([new], "at_distance"):
                if _attached(n, root) and _layer_of(n, of) is None and not any(id(p) in of for p in _below(n)):
                    join(x, n)
                    moved = True
        for n in root.children:
            if _layer_of(n, of) is None and not isinstance(n, Tracker) and (x := _about(n, of)) is not None:
                join(x, n)
                moved = True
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


def _about(top: Node, of: dict):
    """The layer of what `top` was made about, all of it, or of what a morph in `top` morphs."""
    for n in _below(top):
        for way in n.__dict__.get(in_frame._WITH, ()):
            got = [next((l for s in nodes if (l := _layer_of(s, of)) is not None), None) for nodes in way]
            if got and got[0] is not None and all(x is got[0] for x in got):
                return got[0]
        if isinstance(n, Morph) and (x := _layer_of(n.source, of)) is not None:
            return x
    return None


def _refuse_lost(handles: list, of: dict, root: Node) -> None:
    from .handle import family_nodes

    for h in handles:
        if (made := h.__dict__.get("_copy_of")) is not None and any(
                _attached(n, root) and _layer_of(n, of) is None for n in family_nodes([h], "at_distance")):
            _refuse(f"{_said(h)} is a copy of {made[0]}, whose place before the camera a line after a play had changed, and does not "
                    "take that place over. Say where the copy stands: copy.at_distance(20), copy.fix_in_frame() or "
                    "copy.make_flat()", made[1])


def _refuse_3d(root: Node, x: _Layer) -> None:
    from palladion.timeline.view import in_world

    found = in_world(root, cameras=False)
    if found is not None:
        _refuse(f"{_said(x.handle)} stands at a distance, and the scene holds {found[1]}, {_name(found[0])}: drawn layers and 3D in one "
                "space are not built yet. Put the 3D into a scene of its own, or leave the drawing flat, over the 3D", x.site)


def _camera_moves(scene, camera) -> bool:
    """Whether anything is seen elsewhere at one moment than at another."""
    view = scene.__dict__.get("_view")
    nodes = ([] if view is None else [view]) + ([] if camera is None else [camera.node, *(t.node for t in camera._trackers())])
    return any(n.clips() or any(any(is_expr(fold(c)) for c in (v if isinstance(v, tuple) else (v,)))
                                for v in n.stated_properties().values()) for n in nodes if n is not (camera and camera.node))


def _refuse_apart(root: Node, of: dict, moves: bool) -> None:
    """Refuses what goes on every frame by where a thing stands in the layout, and is seen as another than that is."""
    from palladion.expr.containers import expressions

    if not moves and not any(x.steps or x.tracker is not None and x.tracker.node.clips() for x in of.values()):
        return
    for n in _preorder(root):
        if n is root or isinstance(n, (Tracker, CameraNode, Morph)) or n.type_name in in_frame._OWN:
            continue
        mine = _layer_of(n, of)
        values = [v for k, v in n.stated_properties().items() if k in in_frame._PLACES]
        values += [v for k, v in vars(n).items() if not k.startswith("_") and k not in ("parent", "children", "world")]
        values += [(c.start, c.end, c.expr) for c in n.clips() if c.prop.name in in_frame._PLACES]
        for root_of in expressions(values, []):
            reads = [e.owner for e in X.leaves(root_of) if e.op == Op.Read]
            seen = {id(_layer_of(r.node, of)) for r in reads if r.channel == "seen"}
            for r in reads:
                if r.channel not in in_frame._SPATIAL:
                    continue
                its = _layer_of(r.node, of)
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


def _write(compiler, x: _Layer, moves: bool) -> None:
    core = compiler.core
    entries, choices = [], []  # and (which entry, the interval at whose start it begins, the line)
    middle = _middle(x.handle) if x.nodes else None
    blurs = _blurs(compiler, x)
    shutter = None

    def entry(stands, at, as_seen, anchor):
        if anchor is None and moves and stands == WORLD and _turns(compiler.s):
            _refuse(f"{_said(x.handle)} stands at a distance under a camera that turns, by its middle, and the script does not know "
                    "where that is: place it by numbers (`x.move_to((x, y, 0))`) before it is given the distance", x.site)
        entries.append(WorldLayer(at, stands, as_seen, stands == WORLD and (blurs if shutter is None else shutter),
                                  anchor or (0.0, 0.0)))

    if x.first is not None:
        shutter = x.first.shutter
        entry(WORLD, _moment(compiler, x.first), False, middle)
        now = 1
    elif x.fixed:
        entry(FIXED, T.SCENE_START, False, middle)
        now = 1
    else:
        now = 0
    first = now
    for i, (item, interval) in enumerate(x.steps):
        shutter = shutter if item.shutter is None else item.shutter
        if i + 1 < len(x.steps) and _at_once(compiler, item, x.steps[i + 1][0]):
            continue  # another line follows it at the same moment
        if item.stands == FLAT and not entries:
            continue  # flat already
        entry(item.stands, interval.start, bool(entries) or item.stands != WORLD, item.anchor or middle)
        choices.append((len(entries), interval, item.site))
    if not entries or not x.nodes:
        return
    node = x.node = _one_node(compiler, x, entries)
    node.world = tuple(entries)
    if first:
        node.world_choice = float(first)
    for k, interval, site in choices:
        node.tween("world_choice", to=float(k), start=float(now), during=interval, site=site)
        now = k
    if x.tracker is not None:
        node.distance = _value(x.tracker)
        was, line = x.handle.__dict__.get("_as_it_was", (None, None))
        if was is not None and is_expr(_value(was)):  # a copy's: the original's, up to the line that made it
            node.distance = X.where(X.time(since=line) < -_SOON, _value(was), node.base("distance"))
    if node not in x.nodes:  # it stands among the others where the first of its parts does
        top = x.nodes[0]
        fixed = [k for k, e in enumerate(entries, 1) if e.stands == FIXED]
        z = top.base("z_index") if not top.clips("z_index") else top.read("z_index")
        if fixed:
            up = X.where(_any_of([X.eq(node.read("world_choice"), float(k)) for k in fixed]), _OVER, 0.0)
            z = z + up
        node.z_index = z
        node.paint_rank = top.base("paint_rank") if not top.clips("paint_rank") else top.read("paint_rank")
    core.enroll(node)


def _value(tracker):
    """What a tracker holds: a number where nothing changes it."""
    value = tracker.base
    return value if _still(value) and not tracker.node.clips() else tracker.node.read("value")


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
    """Whether nothing takes time between two items."""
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
                    c.group_part != fb.Part.Content for c in a.children):
                _refuse(f"{_said(x.handle)} is given a distance inside {_name(a)}, which is drawn as one picture and stands at one "
                        "distance: give the whole of it the distance, or take this part out", x.site)
    if len(nodes) == 1 and not any(e.stands == FIXED for e in entries):
        if nodes[0].blend not in _BLENDS:
            _refuse(f"{_said(x.handle)} stands at a distance and has a blend that its layer cannot have: layers in the world lie on "
                    'one another normally, add their light (blend="plus") or darken (blend="multiply")', x.site)
        return nodes[0]
    parent, = parents.values() if len(parents) == 1 else (None,)
    if parent is None or parent is not compiler.core.root and type(parent) is not Group:
        _refuse(f"{_said(x.handle)} is given a distance, and its parts are placed by different owners, or by a layout: give the "
                "whole they are in the distance", x.site)
    node = Group(type_name="AtDistance")
    node.site = x.site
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

    if x.tracker is not None and (not _still(x.tracker.base) or any(not _instant(compiler, c) for c in x.tracker.node.clips())):
        return False
    for top in x.nodes:
        for n in _below(top):
            if isinstance(n, Morph):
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

    scene = compiler.s
    view = scene.__dict__.get("_view")
    still = not moved(view)
    known = {}
    shifted = camera is not None and "lens_shift" in camera.node.stated_properties()
    if of or not still or shifted:
        for values, whole in scene.__dict__.get("_sights", ()):
            known.update((id(v), X.lift(w)) for v, w in zip(values, whole(), strict=True) if is_expr(v))
    pane = scene.__dict__.get("_glass")
    if pane is None:
        return
    ahead = float(CameraNode.frame_distance if camera is None else camera.node.frame_distance)
    flat = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0, ahead)

    def as_laid_out(n: Node) -> bool:
        """Whether `n` is seen just where the layout has it, all through."""
        return (still or in_frame.is_held(n)) and not any(id(a) in of for a in (n, *_above(n)))

    def of_node(n: Node):
        def leaf(e):
            if e.op != Op.Read or e.owner.node is not pane and e.owner.channel != "seen":
                return None
            r = e.owner
            if r.channel == "seen":
                by = n if r.node is pane else r.node
                if isinstance(by, Tracker) and not still:  # a value goes by the picture, as what is flat does
                    k = r.component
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


def _layer_of(n: Node, of: dict):
    while n is not None:
        if id(n) in of:
            return of[id(n)]
        n = n.parent
    return None


def _name(n: Node) -> str:
    return in_frame._name(n)


__all__ = ["Stand", "at_distance", "glass", "make_flat", "move_to_distance", "on_glass", "place", "seen_node", "wanted"]
