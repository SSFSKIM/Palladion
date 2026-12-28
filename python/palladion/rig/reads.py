"""What a script reads of a figure at one of its lines, and how the figure's expressions are written: shared by the rig's
objects (`figure`, `drawn`, `acting`)."""

from __future__ import annotations

import contextlib
import contextvars
import functools
import weakref
from types import SimpleNamespace
from typing import Mapping

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject.membership import _PROBE, _affine, _is_root
from palladion.mobject.tracker import ValueTracker
from palladion.mobject.values import fold, point

NONE3 = (None, None, None)


#: Whether what is read now is read as the film begins, also what that asks of a joint in its turn (`as_it_begins`).
_begins = contextvars.ContextVar("palladion_rig_reads_as_it_begins", default=False)


def _script():
    """The script's account of the film so far, or None, where what is read is read as the film begins: before a play, while its package is written, when the script is
    over and the plays are clips, and where its scene is gone."""
    from palladion.timeline.script_state import current

    state = None if _begins.get() else current()
    scene = None if state is None else state._scene()
    return None if scene is None or scene.core.is_compiling else state


def on_stage(node=None) -> list:
    """What this line of the script has on the stage by itself, in the scene that a node is in, or that is under way."""
    return [h if (state := _script()) is None else state.state(h) for h in staged(node)]


def staged(node=None) -> list:
    """The handles of that, as the author has them."""
    from palladion.timeline.scene import scenes

    if (state := _script()) is not None:
        facts = state.facts
        return [h for k, h in list(facts.pinned.items()) if k in facts.put and facts.there(h)]
    while node is not None and node.parent is not None:
        node = node.parent
    made = scenes()
    return list(next((s for s in made if s.core.root is node), made[-1])._handles) if made else []


def now(values, what: str, later: float = 0.0, instead: Mapping | None = None) -> np.ndarray:
    """Expressions as numbers: at the line of the script that asks, else as the film begins. `later`: what goes by the time is so many seconds on.
    `instead`: other numbers of what some of their reads give."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline.script_state import CODE, _ValueUnknown

    state = _script()
    ev = _reader()(what, state)
    ev.later, ev.instead = later, instead or {}
    a = np.asarray(values, dtype=object)
    try:
        with np.errstate(all="ignore"):
            of = [v for v in a.reshape(-1)]
            try:
                out = [float(ev.value(v, None)) if isinstance(v, X.Expr) else float(v) for v in of]
            except RecursionError:  # somebody who leans on one who leans on something is a long sum
                out = [float(ev.long(v)) if isinstance(v, X.Expr) else float(v) for v in of]
    except _ValueUnknown as e:
        raise DiagnosticError(CODE, f"{what} is not known at this line of the script: {e}. `.live` reads it as the film has it",
                              *X.call_site()) from None
    except RecursionError:
        raise ValueError(f"{what} depends on itself: what it follows follows it in turn, as two hands do that are each put on the other. Put one where "
                         "both are to be, `{\"at\": (x, y)}`, and the other on that one") from None
    return np.array(out, dtype=float).reshape(a.shape)


_LINE: list = [None]


@contextlib.contextmanager
def at_one_line():
    """While an act is worked out the script stands at one line, and what is read of others there is read once (`once`)."""
    before, _LINE[0] = _LINE[0], {} if _LINE[0] is None else _LINE[0]
    try:
        yield
    finally:
        _LINE[0] = before


def once(key, make):
    """What `make()` gives, kept for as long as the script stands at this line where that is known (`at_one_line`), for what others are being asked meanwhile."""
    if (kept := _LINE[0]) is None:
        return make()
    from . import holding

    key = key, getattr(_script(), "ahead", None), tuple((h.nth, h.bare, h.foreseen, h.leans(), *map(str, h.asked)) for h in holding.all_held() if h.bare or h.asked or h.foreseen or h.leans()) if holding._ANY[0] else ()
    if key not in kept:
        kept[key] = make(), make  # which holds on to what the key names by its id
    return kept[key][0]


def is_scene(node) -> bool:
    """Whether what lies in a node has the scene's coordinates: its root's, and the 2D camera's view of it."""
    from palladion.timeline.view import _View  # whose type name a `P.View` has too

    return _is_root(node) or isinstance(node, _View) and node.parent is not None and _is_root(node.parent)


def as_it_begins(value, instead: Mapping | None = None, of_all: bool = False, before=None) -> float:
    """What an expression is as the film begins, or would be with other numbers `instead` of what some of its reads give, or of the
    "time". `of_all`: also where it asks after the last play for a joint that these moved, or for a drawing by itself, of which its node alone says where it is.
    `before`: a reader that has worked out others so (`a_reader`), whose parts it then has no need to work out again."""
    ev = before or _reader()("a place", None)
    ev.held.append(value)  # what was worked out is kept by the ids of what it is made of
    ev.instead, ev.of_all = instead or {}, of_all
    token = _begins.set(of_all or _begins.get())
    try:
        with np.errstate(all="ignore"):
            return float(ev.value(value, None))
    finally:
        _begins.reset(token)


def a_reader():
    """What keeps what `as_it_begins` works out, for many values of one moment at which nothing is changed."""
    return _reader()("a place", None)


@contextlib.contextmanager
def beginning():
    """While held, what is read of an object is as the film begins, wherever the plays of the script have left it. Gives `as_it_begins` for many values
    at once."""
    from palladion.mobject import plain_reads

    ev = _reader()("a place", None)

    def number(value) -> float:
        if not isinstance(value, X.Expr):
            return float(value)
        ev.held.append(value)  # what was worked out is kept by the ids of what it is made of
        with np.errstate(all="ignore"):
            return float(ev.value(value, None))

    was, plain_reads.HOOK[0] = plain_reads.HOOK[0], None
    try:
        with plain_reads.Off():
            yield number
    finally:
        plain_reads.HOOK[0] = was


def as_left(value, state) -> float:
    """What an expression is where the plays of a script, by the `state` of it, left what it reads."""
    with np.errstate(all="ignore"):
        return float(_reader()("a place", state).value(value, None))


@functools.cache
def _reader():
    from palladion.plot.regions import _TIMED, _AtBase, _prop_named  # which imports half the library

    class Now(_AtBase):
        """What an expression reads, as the plays before this line left it: values, joints, the place of a figure, and the box
        of an object it follows."""

        def __init__(self, what: str, state):
            super().__init__(what, state._left_at if state is not None else None, None if state is None else state._when)
            self.state = state

        instead: Mapping = {}
        later, of_all = 0.0, False

        def value(self, e, frame):
            if self.state is None and e.op in (X.Op.Time, X.SINCE):  # nothing has begun yet
                return np.float64(self.instead.get("time", self.later))
            v = super().value(e, frame)
            return v + self.later if e.op == X.Op.Time else v

        def long(self, e):
            """`value` of one that has more in it one after the other than Python goes down: what each needs is worked out before it."""
            todo, begun = [e], set()
            while todo:
                x = todo[-1]
                if id(x) in self.memo:
                    todo.pop()
                    continue
                if (need := next((a for a in self._needs(x) if id(a) not in self.memo), None)) is None:
                    self.memo.setdefault(id(x), self.value(x, None))
                    begun.discard(id(x))
                    continue
                if id(need) in begun:
                    raise RecursionError
                begun.add(id(x))
                todo.append(need)
            return self.memo[id(e)]

        def _needs(self, e):
            """What the value of an expression is made of, one after the other, as far as it is."""
            if e.op in (X.Op.Loop, X.Op.LoopResult) or self.when is not None and e.op in _TIMED:
                return
            if e.op == X.Op.Select:
                yield e.args[0]
                yield e.args[1] if self.memo[id(e.args[0])] != 0 else e.args[2]
            elif e.op != X.Op.Read:
                yield from (a for a in e.args if not a.has_loop)
            elif (t := e.owner).channel == "property" and not t.captured and t not in self.instead and not {"_at_rest", "_says_now"} & t.node.__dict__.keys():
                name = _prop_named(t.node, t.property).name
                v = t.node.current(name) if self.other is None else self.other(t.node, name)
                c = v[t.component] if isinstance(v, (tuple, list, np.ndarray)) else v
                if isinstance(c, X.Expr):
                    self.held.append(c)
                    yield c

        def _read(self, target, frame):
            if target in self.instead:
                return np.float64(self.instead[target])
            if target.channel == "property" and "_at_rest" in target.node.__dict__:
                return np.float64(target.node._at_rest[target.component])
            if target.channel == "property" and "_says_now" in target.node.__dict__:  # what the film finds out frame by frame, as the script has it
                said = self.__dict__.setdefault("said", {})
                if id(target.node) not in said:
                    said[id(target.node)] = target.node._says_now()
                return np.float64(said[id(target.node)][target.component])
            if target.channel == "property":
                return super()._read(target, frame)
            if target.channel == "rig_number":  # what a solid figure's rig says of a part of it (`figures.stage`)
                said = self.__dict__.setdefault("rigs", {})
                if (of := (id(target.node), target.component // 13)) not in said:
                    said[of] = target.node._figure()._numbers_now(of[1])
                return np.float64(said[of][target.component % 13])
            from palladion.mobject.embed import _card_above
            from palladion.mobject.plain_reads import _box_component
            from palladion.timeline.settled import _world

            if (of := target.node.__dict__.get("_moves_with")) is not None and target.channel == "world":  # the hand that has a thing
                return np.float64(of.matrix_now()[target.component])
            h = _whose(target)
            if h is None and self.of_all and target.channel == "world":
                h = SimpleNamespace(node=target.node)
            if h is not None and target.frame is not None and target.frame is _card_above(target.node):
                return self._on_card(target, h, frame)
            if h is None or not (target.frame is None or is_scene(target.frame)) or target.channel not in ("world", "anchor_box", "points_box"):
                return super()._read(target, frame)
            if target.channel == "world" and hasattr(h, "_world_now"):  # a part of a solid figure
                col, row = divmod(target.component, 4)
                stands = self.__dict__.setdefault("stands", {})
                if id(h) not in stands:
                    stands[id(h)] = h._world_now()
                return np.float64(stands[id(h)][row, col])
            if self.state is not None:
                there = self.state.answer(h, "get_center")
                h = h if there is None else there  # whose truth is whether anything is in it, which takes going through all of it
            v = _world(h, target.component) if target.channel == "world" else _box_component(h, target.channel, target.component)
            if isinstance(v, X.Expr):
                self.held.append(v)
                return self.value(v, frame)
            return np.float64(v)

        def _on_card(self, target, h, frame):
            """What is read of where something lies on its card in the world (`embed.on_its_card`), by where both are in the scene."""
            def number(v) -> float:
                if isinstance(v, X.Expr):
                    self.held.append(v)
                    return float(self.value(v, frame))
                return float(v)

            def world(node) -> np.ndarray:
                return np.reshape([number(node.read_world(k)) for k in range(16)], (4, 4))

            card = world(target.frame)
            if abs(np.linalg.det(card)) < 1e-18:
                raise ValueError(f"{target!r}: its card has no size yet")
            if target.channel == "world":
                return np.float64((world(target.node) @ np.linalg.inv(card)).reshape(-1)[target.component])
            p = h.get_points_defining_boundary() if target.channel == "anchor_box" else h.get_all_points()
            p = np.array([[number(v) for v in q] + [1.0] for q in p]).reshape(-1, 4) @ np.linalg.inv(card)
            return np.float64((p.min(0) if target.component < 3 else p.max(0))[target.component % 3] if len(p) else 0.0)

    return Now


def _whose(target):
    """The object whose place or box a read is of. One of a plain group's box names the group, and is of a member's node."""
    h = getattr(target, "group", None)
    if h is not None and h.node is None:
        h = next((m for m in h.get_family() if m.node is target.node), None)
    if h is None:
        h = getattr(target.node, "_palladion_owner", None)
    return _KNOWN.get(id(target.node)) if h is None else h  # one with nothing in it is as good as false


#: Objects that a formula of a figure reads the place of, by their nodes, which don't name them.
_KNOWN: weakref.WeakValueDictionary = weakref.WeakValueDictionary()


def world_of(handle) -> list:
    """The six numbers by which an object's own coordinates lie in the plane of the scene, on every frame, for a formula that a line of the script reads too."""
    _KNOWN[id(handle.node)] = handle
    return [handle.node.read_world(i) for i in (0, 1, 4, 5, 12, 13)]


def both(node) -> tuple:
    """A node or a handle, and what stands for it in the script's own account of the film where that has it."""
    state = _script()
    shadow = None if state is None else state.memo.get(id(node))
    return (node,) if shadow is None else (node, shadow)


def write(node, prop: str, value) -> None:
    """A property's new expression, on the node and on what stands for it in the script's own account of the film. A value or a
    joint that is written so is nothing but its expressions, whatever is played: `_follows` says that to those who ask what the
    plays left it at."""
    if isinstance(node, Tracker):
        node._follows = True
    for n in both(node):
        setattr(n, prop, value)


def held(kept: ValueTracker, comes: ValueTracker):
    """What `hold` has `comes` come to, one value for all of a frame's exposure: for what is there or is not."""
    # A film's first frame is where a step begins and is not stepped to: there it is what it comes to.
    return X.where(kept.node.read("value", 1) > .5, kept.node.read("value", 0), comes.node.read("value", 0))


def hold(kept: ValueTracker, comes: ValueTracker, value) -> None:
    from palladion.timeline.stepped import Stepped

    write(comes.node, "value", (value, 0.0))
    kept.node._stepped = Stepped(lambda dt, n=kept.node, of=comes.node: [(n, lambda _: (of.read("value", 0), 1.0))], hold=True)


def by_itself(value, at_rest: float) -> ValueTracker:
    """A value that goes on by itself, as breath does with the time: a script that reads what goes by it reads it at rest."""
    t = ValueTracker(0.0)
    write(t.node, "value", (value, 0.0))
    t.node._at_rest = (at_rest, 0.0)
    return t


class Pair(ValueTracker):
    """Two numbers that go together: a point's x and y, or one column of a bend."""

    def __init__(self, x=0.0, y=0.0):
        super().__init__(0.0)
        self._set_tracked((fold(x), fold(y)))

    def _of(self, components: tuple):
        return point((*components, 0.0))

    def set_value(self, value):
        self._set_tracked((fold(value[0]), fold(value[1])))
        return self


def place_of(handle, what: str | None = None) -> tuple[np.ndarray, np.ndarray]:
    """A handle's own transform at this line, in the plane. `what` it is asked for: then of one whose place goes by a value it is where that has it now."""
    from palladion.mobject.frame import Frame

    state = _script()
    (a, off), = Frame((handle if state is None else state.state(handle)).node).map_groups([(_PROBE.copy(), NONE3)])
    A, b = _affine(a, off)
    return np.asarray(A, float)[:2, :2], numbers(b[:2], what)


def numbers(values, what: str | None) -> np.ndarray:
    """Coordinates as numbers, those that go by a value as it is at this line if it's said `what` for."""
    return now([*values], what) if what is not None and any(isinstance(fold(v), X.Expr) for v in values) else np.array([float(v) for v in values])


def all_captured(v) -> bool:
    from palladion.timeline.presence import _read_targets

    return all(t.captured for t in _read_targets([v]))


def taken() -> bool:
    return _script() is not None


def current_value(t: ValueTracker):
    """What a value is at this line, a number or what it follows."""
    state = _script()
    return (t if state is None else state.state(t)).node.base("value")[0]


def goes_by(values, nodes) -> bool:
    """Whether what these values say goes, in the end, by any of these nodes: a dot that follows the belt, by an updater too."""
    from palladion.animation.captured import _holds
    from palladion.animation.updaters import _events
    from palladion.mobject.handle import Mobject
    from palladion.timeline.presence import _read_targets, _reads_in_scene, _stated_exprs

    seen, todo, them = set(), [t.node for t in _read_targets([v for v in values if isinstance(v, X.Expr)]) if not t.captured], {*map(id, nodes)}
    while todo:
        n = todo.pop()
        if n is None or id(n) in seen:
            continue
        seen.add(id(n))
        above = [n]
        while above[-1].parent is not None:  # it is where what holds it is
            above.append(above[-1].parent)
        if any(id(a) in them for a in above):
            return True
        reads = [] if _is_root(n) else _reads_in_scene(n, ())
        reads += _read_targets([e for a in above[1:] for e in _stated_exprs(a)])
        todo += [t.node for t in reads if not t.captured]
        named, met = [e.fn for a in above if (h := getattr(a, "_palladion_owner", None)) is not None for e in _events(h) if e.kind == "add"], set()
        while named:
            v = named.pop()
            if id(v) in met:
                continue
            met.add(id(v))
            if isinstance(v, Mobject):
                todo.append(v.node)
            else:
                named += _holds(v) or ()
    return False


def pose_known(figure) -> None:
    """Refuses to read how a figure stands at a line of the script where an act before it has left that unknown."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline.script_state import CODE, _where, _written

    state = _script()
    if state is not None and (mark := state.pose_unknown(figure)) is not None:
        raise DiagnosticError(CODE, f"how {figure!r} stands isn't known at this line of the script: the {_written(mark.item)} at {_where(getattr(mark.item, 'site', None))} "
                              f"{mark.why}. {mark.remedy}".rstrip(), *X.call_site())


def leaves_of(values) -> dict:
    """What expressions read that changes, the time and the reads, each once and in their order: the keys of a dict."""
    return dict.fromkeys(e for e in X.leaves(*(v for v in values if isinstance(v, X.Expr))) if e.has_time)


def otherwise(values, leaves, what: str) -> list[np.ndarray]:
    """Values as numbers at this line, and as they would be were `leaves`, which they read, anything else: rows that are alike are of values
    that don't go by them."""
    out, at = [now(values, what)], dict(zip(leaves, now(list(leaves), what).tolist()))
    for by in (.013, -.029, .61, -1.37):
        moved = {e: v + by * (1 + .3 * k) for k, (e, v) in enumerate(at.items())}
        row = now(X.replace_leaves(values, moved.get), what)
        if np.isfinite(row).all():
            out.append(row)
    return out
