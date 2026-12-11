"""Manim's updaters as step clips (C3 AD7, AD13; V5's updater emitter, head 1: the default
frame clock).

A Manim updater, `fn(m)` or `fn(m, dt)`, attached to a handle with `add_updater`, becomes
V1's step clips (`Node.step`) on the properties it writes: the build iterates each once a
frame and bakes it. Manim's names on the handle (`Mobject.add_updater`, `remove_updater`,
`clear_updaters`, `suspend_updating`, `resume_updating`) record what is attached and when
(`at=`, a timeline point: an item's `.start` or `.end`; by default the scene's start), and
the compile hands the record to `emit` once every animation's clips are written.

**What an updater writes.** The updater runs once, at the compile, on views of the
handles it reaches (`mobject.animate`'s views, read live): its first parameter is a view
of the attached handle, `dt` the frame period, and every handle it names through a
closure, a global, a default, a bound `self` or a container a view as well. Each view
records its edits, and each edited property of each node becomes one step clip whose step
is that edit applied to the property's value at the previous frame (`s.value`); a read of
another handle is the engine's at the frame being stepped (V1's read rule). All of one
handle's updaters in force together are traced as one call, in attach order, as Manim runs
them (`Mobject.update`); handles step in Manim's update order (the scene's objects as
added, each family top down), one `Updater` per handle (`Updater(key=...)`).

**Classified by path, per written property** (AD13, binding). A write reached from the
first parameter (its members, its family, a verb's returned `self`) is the argument's;
any other, the same object through a closure included, is a captured name's. Only an
updater attached while its object is under an animation whose copies are live is
classified; one never under such an animation is traced with its first parameter and its
captured names one object, and its writes are taken whichever way they reach it.

**Under an animation on its object** (AD7; Manim suspends an object's updaters for an
animation that plays on it, and the animation's copies may run them):

- Live copies (a top-level animation, a `Succession`'s member): what the updater writes
  through its argument steps on through the play, unsplit, one step a frame; what it
  writes of the object or its family through a captured name is frozen (the
  interpolation overwrites it each frame): its clip is split around the play and resumes
  from the play's end; a captured write of another object lands, one step a frame.
- Frozen copies (a member of `AnimationGroup`, `LaggedStart`, `LaggedStartMap`, which
  suspend their members' objects for the group's whole span): every clip of the updater
  is split around the group's span and resumes from its end value.
- Refused, only under live copies, each ending with its one remedy: a property of one
  node written both through the argument and through a captured name in one call; a
  trace that differs between the argument as the object and as a copy (an identity test,
  a handle from the argument kept for a later frame); an animation that writes a
  property the step advances from its own old value (Manim adds the two). And under any
  animation: an updater on the source of a `Transform` across its play.

**Named differences** (stated where an author meets them): a captured read of the
animated object, and a follower whose source a later animation of the same play moves,
are read at the frame here, a frame behind in Manim; an object whose updater runs before
the stepped one draws the stepped value at its own frame (AD13); Manim's zero step on
the first frame of every play and wait is `frame_clock="manim"`'s, which this head does
not build.

**Seams.** What V3's compile does not give yet is asked through one function each,
raising its own `WaitsForV3` subclass (`WAITING`): which items suspend a node and over
what span (`suspenders`), the live rule that drops an animation's own change of a
property an updater writes through its argument (`live`), whether an object is on
Manim's scene list where an owner of it comes or goes (`on_scene`), and the compile's
call into this module (`emit`). An animation beside an updater on another object that writes
what the updater writes waits for the compile too (`beside`).
"""

from __future__ import annotations

import functools
import inspect
import itertools
import sys
import types
from dataclasses import dataclass, field
from fractions import Fraction

import numpy as np

from palladion.expr import Expr, call_site

# -- what V3 has not built: one seam each ------------------------------------------------


class WaitsForV3(NotImplementedError):
    """A seam's answer needs a read of V3's compile that is not built yet. Each seam raises
    its own subclass (`WAITING`), so a test can name the one it waits for."""

    seam = ""


WAITING = {name: type(f"WaitsForV3_{name}", (WaitsForV3,), {"seam": name})
           for name in ("emit", "suspenders", "live", "beside", "on_scene", "follows")}


class UpdaterRefused(ValueError):
    """An updater the emitter refuses: the message states the facts and ends with the one
    thing to do."""


def emits(compiler_class=None) -> bool:
    """Whether the compile calls `emit` (V3's `Compiler.EMITS_UPDATERS`, set where its
    `compile` calls `updaters.emit(self)` after its leaves' clips are written)."""
    if compiler_class is None:
        from palladion.timeline.compile import Compiler as compiler_class
    return bool(getattr(compiler_class, "EMITS_UPDATERS", False))


def suspenders(compiler, node, prop=None) -> list:
    """`(item, interval)` for each item whose updater suspension holds `node` (AD7), the
    interval the one it suspends over: V3's `Compiler.suspenders(node, prop=None)`, from
    `Animation._plan` on. A member of a lagged group answers as its group, with the
    group's span; a `Succession`'s member with its own; a wrapper as its stand-in.

    Answered here only where the answer cannot depend on V3's read: no animation of the
    timeline names the node or a node that draws it, so nothing suspends it."""
    read = getattr(compiler, "suspenders", None)
    if read is not None:
        return list(read(node, prop))
    if not _named_by_any(compiler, node):
        return []
    raise WAITING["suspenders"](f"which items suspend {_node_name(node)} and over what span waits for V3's "
                                "Compiler.suspenders (AD7)")


def _live_rule(compiler, item, node, prop, updater) -> None:
    """The live rule (AD7): under live copies, an animation's own change of a property an
    updater writes through its argument does not show (Manim's copies follow the updater),
    so the compile writes no clip of the animation's there. V3's, not built: the compile
    writes the animation's clip, which would overlap the step clip."""
    raise WAITING["live"](f"{type(item).__name__} writes {_node_name(node)}'s {prop}, which {updater} sets each "
                          "frame: dropping the animation's own change there waits for V3's live rule (AD7)")


def _named_by_any(compiler, node) -> bool:
    """Whether an animation of the timeline names `node`, or a node that draws it, among
    its subjects (a group's explicit `group` included)."""
    from palladion.timeline.animation import Animation

    chain = set()
    n = node
    while n is not None:
        chain.add(id(n))
        n = n.parent
    for it in compiler.items:
        if not isinstance(it, Animation):
            continue
        try:
            nodes = list(it.subjects())
        except Exception:  # a subject the compile itself refuses later: not ours to answer
            return True
        g = getattr(it, "group", None)
        if g is not None and hasattr(g, "family_nodes"):
            nodes += g.family_nodes()
        if any(id(x) in chain for x in nodes):
            return True
    return False


def _node_name(node) -> str:
    return f"{node.type_name}[{node.key!r}]" if getattr(node, "key", None) else node.type_name


# -- the attach surface: Manim's names on the handle --------------------------------------
# The record is the handle's own (`__dict__[_LOG]`), a list of events in call order, so
# `copy()` carries it as Manim's copy carries `updaters`, and a copy's updaters are the
# original's (their captured names still name what they named).

_LOG = "_updaters"


@dataclass(frozen=True, eq=False)
class _Event:
    kind: str  # "add" | "remove" | "clear" | "suspend" | "resume"
    fn: object = None
    index: int | None = None
    at: object = None  # a TimePoint, or None: the scene's start
    site: tuple = ("<unknown>", 0)


def _point(at, what: str):
    from palladion.timeline.animation import TimePoint

    if at is None or isinstance(at, TimePoint):
        return at
    raise TypeError(f"{what}(at=...) takes an item's .start or .end, or None for the scene's start, not "
                    f"{type(at).__name__}")


def _record(handle, event: _Event) -> None:
    handle.__dict__.setdefault(_LOG, []).append(event)


def _takes_dt(fn) -> bool:
    """Manim's test (`Mobject.update`): the step goes to a parameter named `dt`."""
    try:
        return "dt" in inspect.signature(fn).parameters
    except (TypeError, ValueError):
        return False


def _call_now(handle, fn) -> None:
    """Manim's call of an updater at the line (`call_updater`, `resume_updating`): run on
    the handle itself, a base edit, with a zero step."""
    if _takes_dt(fn):
        fn(handle, 0)
    else:
        fn(handle)


def add_updater(handle, update_function, index=None, call_updater=False, *, at=None):
    """Manim's `Mobject.add_updater`: `update_function(m)` or `update_function(m, dt)` runs
    on `handle` every frame from `at` (the scene's start by default) until it is removed,
    as step clips (this module's docstring). `index` places it among the handle's updaters
    (Manim's list order, the order they run in); `call_updater` runs it once now, with a
    zero step, as a base edit (at a point of the timeline it takes no step there: the
    zero step at a boundary is `frame_clock="manim"`'s). Returns `handle`."""
    if not emits():
        raise WAITING["emit"]("an updater builds once V3's compile calls the updater emitter "
                              "(`updaters.emit`) after its animations' clips are written")
    if not callable(update_function):
        raise TypeError(f"add_updater takes a function of the mobject (and of dt), not "
                        f"{type(update_function).__name__}")
    if index is not None and (isinstance(index, bool) or not isinstance(index, (int, np.integer))):
        raise TypeError(f"add_updater(index=...) is a list index or None, not {index!r}")
    at = _point(at, "add_updater")
    _record(handle, _Event("add", update_function, None if index is None else int(index), at, call_site()))
    if call_updater and at is None:
        _call_now(handle, update_function)
    return handle


def remove_updater(handle, update_function, *, at=None):
    """Manim's `Mobject.remove_updater`: every attachment of `update_function` to `handle`
    stops at `at` (the scene's start by default). Returns `handle`."""
    _record(handle, _Event("remove", update_function, None, _point(at, "remove_updater"), call_site()))
    return handle


def clear_updaters(handle, recursive=True, *, at=None):
    """Manim's `Mobject.clear_updaters`: every updater of `handle`, and with `recursive`
    of its members' (as they stand now), stops at `at`. Returns `handle`."""
    at, site = _point(at, "clear_updaters"), call_site()
    for h in _family(handle, recursive):
        _record(h, _Event("clear", None, None, at, site))
    return handle


def suspend_updating(handle, recursive=True, *, at=None):
    """Manim's `Mobject.suspend_updating`: `handle`'s updaters (with `recursive`, its
    members' too) do not run from `at` until `resume_updating`. Returns `handle`."""
    at, site = _point(at, "suspend_updating"), call_site()
    for h in _family(handle, recursive):
        _record(h, _Event("suspend", None, None, at, site))
    return handle


def resume_updating(handle, recursive=True, *, at=None):
    """Manim's `Mobject.resume_updating`: `handle`'s updaters (with `recursive`, its
    members' too) run again from `at`. At the scene's start Manim's `update(dt=0)` runs
    them once now, as a base edit; at a point of the timeline that zero step is
    `frame_clock="manim"`'s. Returns `handle`."""
    at, site = _point(at, "resume_updating"), call_site()
    family = _family(handle, recursive)
    for h in family:
        _record(h, _Event("resume", None, None, at, site))
    if at is None:
        for h in family:
            for fn in _attached_now(h):
                _call_now(h, fn)
    return handle


def _family(handle, recursive: bool) -> list:
    return list(handle.get_family()) if recursive else [handle]


def _attached_now(handle) -> list:
    """The updaters the record leaves attached and running at the scene's start, in order
    (Manim's `updaters` after the script's calls before the timeline), or none while
    suspended there."""
    fns, suspended = [], False
    for e in handle.__dict__.get(_LOG, ()):
        if e.at is not None:
            continue
        if e.kind == "add":
            if e.index is None:
                fns.append(e.fn)
            else:
                fns.insert(e.index, e.fn)
        elif e.kind == "remove":
            fns = [f for f in fns if f is not e.fn]
        elif e.kind == "clear":
            fns = []
        else:
            suspended = e.kind == "suspend"
    return [] if suspended else fns


# -- the tracer ---------------------------------------------------------------------------

_PKG = __file__.rsplit("/animation/", 1)[0] + "/"  # palladion's own files, its tests excepted


def _internal(file: str) -> bool:
    return file.startswith(_PKG) and "/tests/" not in file[len(_PKG):]


def _author(fn) -> bool:
    """A function of the author's (traced through: its captured names are rebound), not of
    Python, numpy or palladion."""
    code = getattr(fn, "__code__", None)
    if code is None:
        return False
    f = code.co_filename
    return not (_internal(f) or "site-packages" in f or f.startswith(sys.base_prefix) or f.startswith("<frozen"))


class _Chain:
    """What a view's lowering asks of the `.animate` chain that owns it (`mobject.animate`):
    an updater's edit is taken whole, at progress 1."""

    rate_func = staticmethod(lambda p: p)
    lag_ratio = 0.0
    site = ("<updater>", 0)

    def __init__(self):
        self._ends_nodes: list = []

    def alpha(self, p, index: int = 0, count: int = 1):
        return p


_LOGGED: dict = {}


def _logged_class(cls):
    """`cls` (a view's class) whose public methods, when the author's code reaches them,
    are logged with the line, on the view's family (`_Family.log`)."""
    got = _LOGGED.get(cls)
    if got is None:
        def __getattribute__(self, name):
            val = object.__getattribute__(self, name)
            if name[:1] != "_" and callable(val):
                f = sys._getframe(1)
                if not _internal(f.f_code.co_filename):
                    fam = object.__getattribute__(self, "__dict__").get("_vs")
                    if isinstance(fam, _Family):
                        fam.log.append((self, name, (f.f_code.co_filename, f.f_lineno)))
            return val

        got = _LOGGED[cls] = type(cls.__name__, (cls,), {"__getattribute__": __getattribute__,
                                                         "__module__": cls.__module__})
    return got


def _family_views():
    from palladion.mobject.animate import _Views

    class Family(_Views):
        """One family of views of one trace: the argument's, or the captured names'."""

        def __init__(self):
            super().__init__(captured=False, builder=_Chain())
            self.log: list = []  # (view, method, (file, line)) the author's code reached

        def _make(self, real):
            v = super()._make(real)
            v.__class__ = _logged_class(type(v))
            return v

    return Family


_Family = None  # made on first use (`mobject.animate` imports the timeline)


def _new_family():
    global _Family
    if _Family is None:
        _Family = _family_views()
    return _Family()


# Methods that set a property outright: what the property was does not reach what it
# becomes (an updater that only calls these is absolute on that property; one that
# calls anything else on it advances it from its own old value).
_POSITION = {"move_to", "next_to", "set_x", "set_y", "set_z", "set_coord", "align_to", "to_edge", "to_corner",
             "center", "match_x", "match_y", "match_z", "match_coord", "align_on_border", "replace", "surround",
             "put_start_and_end_on", "become", "restore", "set_points", "set_points_as_corners", "match_points"}
_SIZE = {"set_width", "set_height", "set_depth", "scale_to_fit_width", "scale_to_fit_height", "scale_to_fit_depth",
         "stretch_to_fit_width", "stretch_to_fit_height", "stretch_to_fit_depth", "match_width", "match_height",
         "match_depth", "match_dim_size", "rescale_to_fit", "replace", "surround", "become", "restore",
         "put_start_and_end_on"}
SETS = {"translation": _POSITION, "scale": _SIZE, "angle": {"set_angle", "become", "restore", "put_start_and_end_on"},
        "rotation": {"become", "restore"}, "value": {"set_value", "become", "restore"}}


def _sets(prop: str, method: str) -> bool:
    got = SETS.get(prop)
    if got is not None:
        return method in got
    return method.startswith("set_") or method in ("become", "restore", "match_style", "match_color")


@dataclass
class Write:
    """One property of one node an updater writes: its step from the previous frame."""

    node: object
    prop: str
    handle: object  # the handle whose view wrote it
    change: object  # timeline.animation.Change, taken at progress 1
    path: str | None  # "argument" | "captured"; None where the trace did not tell them apart
    incremental: bool  # advanced from its own old value
    lines: list = field(default_factory=list)  # (file, line) of the calls that wrote it
    fn: object = None  # the step itself, where no view's change gives it (a value kept in Python)

    def step(self, s):
        if self.fn is not None:
            return self.fn(s)
        tween = self.change.tween
        if tween is not None and not isinstance(tween[1], Expr) and all(
                isinstance(c, float) for c in np.ravel(np.asarray(tween[1], dtype=object))):
            target = tween[1]
            return tuple(target) if isinstance(target, (tuple, list, np.ndarray)) else (target,)
        return tuple(self.change.value(1.0, tuple(s.value)))


@dataclass
class Trace:
    """What one call of a handle's updaters writes (`trace`)."""

    writes: dict  # (id(node), prop) -> Write
    both: list  # (node, prop, argument's lines, captured lines): one property written both ways
    log: list  # (path, method, (file, line)) of every call the author's code made on a view


def trace(fns, handle, *, dt: float, split: bool = False, state=None) -> Trace:
    """Runs `fns` (a handle's updaters, in order) once on views of `handle` and of what
    they capture, with `dt` the frame period, and gives each property of each node they
    write as a `Write`. With `split`, the first parameter's views and the captured names'
    are apart, as Manim's copies are from the object (`m is d` is False), and each write
    is told by its path; without, they are one object, as outside a play.

    State the call keeps in Python, a number in a closure, a global, a container's item or
    an author's object's attribute that it advances, is state outside the mobject (AD13's
    case 2): `state(place, label, value)` gives the expression that stands for it at the
    previous frame (a read of a value the emitter steps), and the trace is run again on
    those reads; the number the call leaves there is that value's step (a `Write` on the
    node `state` read). Refused here: other state kept in Python (a list grown, an array
    changed), or any where `state` is None; an edit of a handle the call reaches by a
    path the trace does not rebind."""
    fns = list(fns) if isinstance(fns, (list, tuple)) else [fns]
    first = _run(fns, handle, dt, split, {})
    kept = first[2].kept()
    if not kept:
        return _traced(*first)
    numbers = [(place, label, v) for place, label, v, _ in kept if _scalar(v)]
    if state is None or len(numbers) < len(kept):
        name = next((label for _, label, v, _ in kept if state is None or not _scalar(v)), kept[0][1])
        raise UpdaterRefused(
            f"{_updater_name(fns[0])} keeps state in Python between frames ({', '.join(dict.fromkeys(k[1] for k in kept))}), "
            "which a step clip carries only where it is a number: each frame's step is traced once, at the compile. "
            f"Keep {name} on a ValueTracker, read with get_value() and advanced with increment_value().")
    inject = {place: state(place, label, v) for place, label, v in numbers}
    again = _run(fns, handle, dt, split, inject)
    out = _traced(*again)
    for place, label, now in again[2].states(inject):
        node = inject[place][1]
        out.writes[(id(node), "value")] = Write(node, "value", None, None, "captured", True, [],
                                                fn=_state_step(now, node))
    return out


def _scalar(v) -> bool:
    return isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, bool)


def _state_step(now, node):
    from palladion.expr import lift

    second = node._prop("value").components

    def step(s):
        return (lift(now),) + tuple(s.value[1:second])

    return step


def _run(fns, handle, dt, split, inject) -> tuple:
    arg_family = _new_family()
    cap_family = _new_family() if split else arg_family
    capture = _Capture(cap_family, {k: v[0] for k, v in inject.items()})
    before = _snapshot(handle)
    arg = arg_family.view(handle)
    for fn in fns:
        g = capture.value(fn, getattr(fn, "__name__", "the updater"))
        if _takes_dt(fn):
            g(arg, dt)
        else:
            g(arg)
    _refuse_reached(handle, before, fns[0])
    return arg_family, cap_family, capture, split


def _traced(arg_family, cap_family, capture, split) -> Trace:
    writes: dict = {}
    both: list = []
    log = []
    families = ((arg_family, "argument"), (cap_family, "captured")) if split else ((arg_family, None),)
    chain = arg_family.builder
    for fam, path in families:
        log += [(path, name, line) for _, name, line in fam.log]
        for v, changes in _changes_of(fam, chain):
            calls = _calls_on(fam, v)
            for ch in changes:
                key = (id(ch.node), ch.prop)
                incremental = not any(_sets(ch.prop, name) for name, _ in calls)
                w = Write(ch.node, ch.prop, v._real, ch, path, incremental, [line for _, line in calls])
                if key in writes:
                    both.append((ch.node, ch.prop, writes[key].lines, w.lines))
                    continue
                writes[key] = w
    return Trace(writes, both, log)


def _changes_of(fam, chain) -> list:
    """`(view, its changes)` for each view of `fam` that recorded an edit, and the paint a
    view records on the other nodes that draw its handle's paint (`.animate`'s rule)."""
    out = []
    for v in list(fam.views.values()):
        changes = list(v._changes(chain, 0, 1))
        if v._paint:
            written = {(id(c.node), c.prop) for c in changes}
            own = v._real.node
            for n in v._real._paint_nodes():
                if n is not own:
                    changes += [c for c in v._paint_changes(chain, 0, 1, n)
                                if (id(n), c.prop) not in written and c.prop in v._drawn_whole]
        if changes:
            out.append((v, changes))
    return out


def _calls_on(fam, v) -> list:
    """`(method, (file, line))` of the author's calls that reach view `v`: on it, or on a
    view whose family holds it."""
    out = []
    for u, name, line in fam.log:
        if u is v or any(m is v for m in _view_family(u)):
            out.append((name, line))
    return out


def _view_family(v) -> list:
    try:
        return list(v.get_family())
    except Exception:
        return [v]


def _snapshot(handle) -> dict:
    """What the trace must leave as it is: every node's authored values in the tree that
    holds `handle`, by identity (a write replaces the stored object)."""
    top = handle.node
    while top is not None and top.parent is not None:
        top = top.parent
    out = {}
    stack = [top] if top is not None else []
    while stack:
        n = stack.pop()
        out[id(n)] = (n, n.stated_properties())
        stack.extend(n.children)
    return out


def _refuse_reached(handle, before: dict, fn) -> None:
    for n, props in before.values():
        now = n.stated_properties()
        changed = [k for k in set(props) | set(now) if props.get(k) is not now.get(k)]
        if changed:
            raise UpdaterRefused(
                f"{_updater_name(fn)} changes {_node_name(n)}'s {changed[0]} through a name the emitter does not "
                "follow (an attribute of a library's object, a function outside the author's code), so "
                "the change would be made once, now, and never stepped. Pass that object to the updater through "
                "a closure, a global or its first parameter.")


class _Capture:
    """The captured names of one trace, each rebound to what the trace reads: a handle as
    its view in the trace's family, a container as a copy holding the same, an author's
    function as a copy whose captured names are rebound in turn, an author's object as a
    stand-in that reads its attributes so and keeps what the call sets. What the call
    writes of Python state lands in those copies, where `kept` finds it; `inject` puts an
    expression in a place (`place`: the original cell, container and key, or globals and
    name) in place of the number there."""

    def __init__(self, family, inject: dict | None = None):
        self.family = family
        self.inject = inject or {}
        self.made: dict = {}
        self.globals: dict = {}  # id(a function's globals) -> (the copy, {name: what was put there})
        self.places: list = []  # (place, label, original value, getter of what is there now, what was put)

    def _put(self, place, label: str, original, made, now):
        got = self.inject.get(place)
        put = got if got is not None else made
        self.places.append((place, label, original, now, put))
        return put

    def value(self, v, label: str):
        from palladion.mobject.handle import Mobject

        if isinstance(v, Mobject):
            return self.family.viewed(v)
        got = self.made.get(id(v))
        if got is not None:
            return got[1]
        if isinstance(v, types.MethodType):
            out = types.MethodType(self.value(v.__func__, label), self.value(v.__self__, label))
        elif isinstance(v, functools.partial):
            out = functools.partial(self.value(v.func, label), *[self.value(a, label) for a in v.args],
                                    **{k: self.value(x, label) for k, x in v.keywords.items()})
        elif isinstance(v, types.FunctionType) and _author(v):
            return self._function(v)
        elif type(v) in (list, dict, set):
            return self._container(v, label)
        elif type(v) is tuple:
            return tuple(self.value(x, label) for x in v)
        elif isinstance(v, np.ndarray) and v.dtype != object:
            out = v.copy()
            self.places.append((("array", id(v)), label, v, lambda out=out: out, None))
        elif _author_object(v):
            out = _Stand(v, self, label)
        else:
            return v
        self.made[id(v)] = (v, out)  # the original kept alive, so its id is not reused meanwhile
        return out

    def _container(self, v, label: str):
        if isinstance(v, dict):
            out: dict = {}
            self.made[id(v)] = (v, out)
            for k, x in v.items():
                out[k] = self._put(("item", id(v), k), label, x, self.value(x, f"{label}[{k!r}]"),
                                   lambda out=out, k=k: out.get(k, _GONE))
            self.places.append((("keys", id(v)), label, tuple(v), lambda out=out: tuple(out), tuple(v)))
            return out
        if isinstance(v, set):
            out = set(v)
            self.made[id(v)] = (v, out)
            self.places.append((("set", id(v)), label, frozenset(v), lambda out=out: frozenset(out), frozenset(v)))
            return out
        out = []
        self.made[id(v)] = (v, out)
        for i, x in enumerate(v):
            out.append(self._put(("item", id(v), i), label, x, self.value(x, f"{label}[{i}]"),
                                 lambda out=out, i=i: out[i] if i < len(out) else _GONE))
        self.places.append((("len", id(v)), label, len(v), lambda out=out: len(out), len(v)))
        return out

    def _function(self, fn):
        code = fn.__code__
        key = id(fn.__globals__)
        space = self.globals.get(key)
        if space is None:
            space = self.globals[key] = (dict(fn.__globals__), set())
        g, done = space
        for name in _global_names(code):
            if name in g and name not in done:
                done.add(name)
                orig = fn.__globals__[name]
                g[name] = self._put(("global", key, name), name, orig, self.value(orig, name),
                                    lambda g=g, name=name: g.get(name, _GONE))
        cells = None
        if fn.__closure__:
            cells = []
            for name, c in zip(code.co_freevars, fn.__closure__, strict=True):
                try:
                    content = c.cell_contents
                except ValueError:  # an empty cell (a name assigned later): as it is
                    cells.append(c)
                    continue
                cell = types.CellType()
                cell.cell_contents = self._put(("cell", id(c)), name, content, self.value(content, name),
                                               lambda cell=cell: _contents(cell))
                cells.append(cell)
            cells = tuple(cells)
        defaults = tuple(self.value(d, "a default") for d in fn.__defaults__) if fn.__defaults__ else None
        out = types.FunctionType(code, g, fn.__name__, defaults, cells)
        if fn.__kwdefaults__:
            out.__kwdefaults__ = {k: self.value(d, k) for k, d in fn.__kwdefaults__.items()}
        out.__dict__.update(fn.__dict__)
        self.made[id(fn)] = (fn, out)
        return out

    def kept(self) -> list:
        """`(place, label, original, now)` for each place the call changed."""
        out = []
        for place, label, original, now, put in self.places:
            got = now()
            if place[0] == "array":
                if not np.array_equal(got, original):
                    out.append((place, label, original, got))
            elif place[0] in ("keys", "set", "len"):
                if got != put:
                    out.append((place, label, original, got))
            elif got is not put:
                out.append((place, label, original, got))
        return out

    def states(self, inject: dict) -> list:
        """`(place, label, what the call left there)` for each injected place."""
        return [(place, label, now()) for place, label, _, now, _ in self.places if place in inject]


_GONE = object()


def _contents(cell):
    try:
        return cell.cell_contents
    except ValueError:
        return _GONE


def _author_object(v) -> bool:
    """An instance of a class of the author's (not a handle, a function or a class)."""
    if isinstance(v, (type, types.ModuleType, types.FunctionType, types.BuiltinFunctionType)):
        return False
    cls = type(v)
    module = sys.modules.get(cls.__module__)
    file = getattr(module, "__file__", None) or ""
    return hasattr(v, "__dict__") and bool(file) and not (_internal(file) or "site-packages" in file
                                                          or file.startswith(sys.base_prefix))


class _Stand:
    """An author's object as a trace reads it: its attributes rebound (`_Capture.value`),
    what the call sets kept here (state, which `_Capture.kept` finds), its methods bound
    to this stand-in."""

    def __init__(self, obj, capture: _Capture, label: str):
        d = object.__getattribute__(self, "__dict__")
        d.update(_obj=obj, _cap=capture, _label=label, _set={})

    def __getattr__(self, name):
        d = object.__getattribute__(self, "__dict__")
        if name in d["_set"]:
            return d["_set"][name]
        obj, cap = d["_obj"], d["_cap"]
        raw = inspect.getattr_static(obj, name, None)
        if isinstance(raw, (types.FunctionType, staticmethod, classmethod)) or name not in getattr(obj, "__dict__", {}):
            got = getattr(type(obj), name, None)
            if isinstance(got, types.FunctionType):
                return types.MethodType(cap.value(got, name), self)
            return cap.value(getattr(obj, name), f"{d['_label']}.{name}")
        orig = obj.__dict__[name]
        put = cap._put(("attr", id(obj), name), f"{d['_label']}.{name}", orig, cap.value(orig, f"{d['_label']}.{name}"),
                       lambda name=name: d["_set"].get(name, _GONE))
        d["_set"][name] = put
        return put

    def __setattr__(self, name, value):
        d = object.__getattribute__(self, "__dict__")
        if name not in d["_set"] and name in getattr(d["_obj"], "__dict__", {}):
            getattr(self, name)  # the place, recorded with what it held
        elif name not in d["_set"]:
            d["_cap"].places.append((("attr", id(d["_obj"]), name), f"{d['_label']}.{name}", _GONE,
                                     lambda name=name: d["_set"].get(name, _GONE), _GONE))
        d["_set"][name] = value


def _global_names(code) -> set:
    names = set(code.co_names)
    for c in code.co_consts:
        if isinstance(c, types.CodeType):
            names |= _global_names(c)
    return names


def _updater_name(fn) -> str:
    name = getattr(fn, "__name__", None)
    if name and name != "<lambda>":
        return f"the updater {name}"
    code = getattr(fn, "__code__", None)
    if code is not None:
        return f"the updater at {_where((code.co_filename, code.co_firstlineno))}"
    return "the updater"


def _where(site) -> str:
    file, line = site
    return f"{file.rsplit('/', 1)[-1]}:{line}"


# -- the emitter --------------------------------------------------------------------------

class _Pt:
    """A point of the timeline: the scene's start or end (`item` None), or an item's start
    or end; `iv`, where given, the core interval whose edge it is (a suspender's span)."""

    __slots__ = ("item", "which", "iv")

    def __init__(self, item, which: str, iv=None):
        self.item, self.which, self.iv = item, which, iv

    def key(self) -> tuple:
        return (id(self.item), self.which)

    def __repr__(self) -> str:
        return f"the scene's {self.which}" if self.item is None else f"{type(self.item).__name__}.{self.which}"


START, END = _Pt(None, "start"), _Pt(None, "end")


class _Clock:
    """The timeline's points as the tree orders them (`compiler.before`), for one compile."""

    def __init__(self, compiler):
        from palladion.timeline.animation import played

        self.c = compiler
        self.root = compiler.items[0]
        self.parent: dict = {}
        stack = [self.root]
        while stack:
            x = stack.pop()
            for k in (*getattr(x, "items", ()), *getattr(x, "animations", ())):
                for y in {id(k): k, id(played(k)): played(k)}.values():
                    self.parent[id(y)] = x
                stack.append(played(k))

    def _children(self, p) -> list:
        from palladion.timeline.animation import played

        return [played(k) for k in (*getattr(p, "items", ()), *getattr(p, "animations", ()))]

    def canon(self, pt: _Pt) -> _Pt:
        """`pt` as the earliest-named point the tree proves at the same instant: an item's
        start is its Parallel's, or its Sequential's (or Succession's) when it is the first;
        an item's end its next sibling's start, or its Sequential's end when it is the last;
        the root's start and end the scene's."""
        from palladion.timeline.animation import Parallel, Sequential, played
        from palladion.timeline.composition import Succession

        while pt.item is not None:
            x = played(pt.item)
            p = self.parent.get(id(x))
            if pt.which == "start":
                if x._at is not None:
                    return pt
                if p is None:
                    return START if x is self.root else pt
                kids = self._children(p)
                if isinstance(p, Parallel) or isinstance(p, (Sequential, Succession)) and kids and kids[0] is x:
                    pt = _Pt(p, "start")
                    continue
                return pt
            if x._until is not None:
                return pt
            if p is None:
                return END if x is self.root else pt
            if isinstance(p, (Sequential, Succession)):
                kids = self._children(p)
                i = next((k for k, y in enumerate(kids) if y is x), None)
                if i is not None and i + 1 < len(kids) and kids[i + 1]._at is None:
                    pt = _Pt(kids[i + 1], "start")
                    continue
                if i is not None and i + 1 == len(kids) and p._until is None:
                    pt = _Pt(p, "end")
                    continue
            return pt
        return pt

    def outermost_group(self, item):
        """`item`, or the outermost animation group holding it: Manim sets up a group's
        members at the group's begin and cleans them up at its finish."""
        from palladion.timeline.composition import AnimationGroup

        out, x = item, self.parent.get(id(item))
        while x is not None:
            if isinstance(x, AnimationGroup):
                out = x
            x = self.parent.get(id(x))
        return out

    def within(self, a, b) -> bool:
        """Whether item `a` is inside item `b`."""
        from palladion.timeline.animation import played

        x = self.parent.get(id(played(a)))
        while x is not None:
            if x is played(b) or x is b:
                return True
            x = self.parent.get(id(x))
        return False

    def same(self, a: _Pt, b: _Pt) -> bool:
        if self.canon(a).key() == self.canon(b).key():
            return True
        ta, tb = self.time(a), self.time(b)
        return ta is not None and ta == tb

    # Times where the tree fixes them: fixed lengths, no anchors (a translated scene's).
    def time(self, pt: _Pt):
        """`pt`'s time in seconds where the tree alone fixes it, else None."""
        from palladion.timeline.animation import played

        if pt.item is None:
            return Fraction(0) if pt.which == "start" else self.length(self.root)
        x = played(pt.item)
        start = self.start_of(x)
        if start is None or pt.which == "start":
            return start
        n = self.length(x)
        return None if n is None else start + n

    def start_of(self, x):
        from palladion.rate import linear
        from palladion.timeline.animation import Parallel, Sequential
        from palladion.timeline.composition import AnimationGroup

        if x._at is not None:
            return None
        p = self.parent.get(id(x))
        if p is None:
            return Fraction(0) if x is self.root and x._at is None else None
        at = self.start_of(p)
        if at is None:
            return None
        kids = self._children(p)
        i = next((k for k, y in enumerate(kids) if y is x), None)
        if i is None:
            return None
        if isinstance(p, Sequential):
            before = [self.length(y) for y in kids[:i]]
            return None if any(b is None for b in before) else at + sum(before, Fraction(0))
        if isinstance(p, Parallel):
            return at
        if isinstance(p, AnimationGroup) and p.rate_func is linear and getattr(p, "timings", None):
            n, whole = self.length(p), Fraction(p.max_end_time)
            if n is None or not whole:
                return None
            return at + Fraction(p.timings[i][0]) * n / whole
        return None

    def length(self, x):
        from palladion.timeline.animation import Animation, Parallel, Sequential, played

        x = played(x)
        if x._until is not None:
            return None
        if isinstance(x, (Sequential, Parallel)):
            parts = [self.length(y) for y in self._children(x)]
            if any(n is None for n in parts):
                return None
            if isinstance(x, Sequential):
                return sum(parts, Fraction(0))
            return max(parts, default=Fraction(0))
        if isinstance(x, Animation):
            n = getattr(x, "length", None)
            if n is not None and n[0] == "fixed":
                return Fraction(n[1])
        return None

    def le(self, a: _Pt, b: _Pt) -> bool:
        """Whether the tree proves `a` no later than `b`."""
        ta, tb = self.time(a), self.time(b)
        if ta is not None and tb is not None:
            return ta <= tb
        a, b = self.canon(a), self.canon(b)
        if a.key() == b.key() or a.item is None and a.which == "start" or b.item is None and b.which == "end":
            return True
        if a.item is None or b.item is None:
            return False
        A, B = a.item, b.item
        if A is B:
            return a.which == "start"
        if self.c.before(A, B):
            return True
        if self.within(A, B):
            return b.which == "end"
        if self.within(B, A):
            return a.which == "start"
        return False

    def disjoint(self, item, iv, a: _Pt, b: _Pt) -> bool:
        """Whether `item` (over `iv`) is proved to lie outside [a, b)."""
        return self.le(_Pt(item, "end", iv), a) or self.le(b, _Pt(item, "start", iv))

    def anchor(self, pt: _Pt):
        from palladion.timeline.animation import TimePoint

        if pt.iv is not None:
            return pt.iv.start if pt.which == "start" else pt.iv.end
        if pt.item is None:
            iv = self.c.core.timeline
            return iv.start if pt.which == "start" else iv.end
        return self.c.point(TimePoint(pt.item, pt.which))[0]

    def order(self, pts: list, why) -> list:
        """`pts` from first to last, each instant once; refused where the tree does not order two."""
        out: list = []
        for p in pts:
            k = 0
            while k < len(out) and self.le(out[k], p):
                if self.same(out[k], p):
                    break
                k += 1
            if k < len(out) and self.same(out[k], p):
                continue
            if k < len(out) and not self.le(p, out[k]) or k > 0 and not self.le(out[k - 1], p):
                raise UpdaterRefused(why(p))
            out.insert(k, p)
        return out


@dataclass
class _Piece:
    write: Write
    start: _Pt
    end: _Pt
    rank: int
    fns: list  # the updaters traced together (for messages)


def emit(compiler) -> None:
    """Writes the scene's updaters as step clips (this module's docstring). V3's compile
    calls it once every animation's clips are written (`Compiler.EMITS_UPDATERS`)."""
    from palladion.core import Updater
    from palladion.core import timing as T

    handles = [h for h in _scene_handles(compiler) if h.__dict__.get(_LOG)]
    if not handles:
        return
    clock = _Clock(compiler)
    dt = compiler.core.frame / T.FLICKS_PER_SECOND
    pieces: dict = {}  # (id(node), prop) -> [_Piece]
    ranks = {}
    state = _State(compiler)
    for h in handles:
        for seg_start, seg_end, entries in _segments(compiler, clock, h):
            ranks.setdefault(id(h), len(ranks))
            _emit_segment(compiler, clock, h, ranks[id(h)], seg_start, seg_end, entries, dt, pieces, state)
    updaters = {r: Updater(key=(float(r),)) for r in ranks.values()}
    for (_, prop), ps in pieces.items():
        for group in _composed(clock, ps):
            first = group[0]
            node = first.write.node
            iv = _span(compiler, clock, first.start, first.end, first.fns[0])
            node.step(prop, [w.step for w in (p.write for p in group)], during=iv, updater=updaters[first.rank],
                      site=_site_of(first.fns[0]))


def _site_of(fn):
    code = getattr(getattr(fn, "__func__", fn), "__code__", None)
    return (code.co_filename, code.co_firstlineno) if code is not None else None


def _span(compiler, clock: _Clock, a: _Pt, b: _Pt, fn):
    from palladion.core import timing as T

    core = compiler.core
    site = _site_of(fn)
    iv = core.beat(0, min=0, max=T.Flicks(T.INT64_MAX), weight=0, label="updater", site=site)
    core.constrain(clock.anchor(a), iv.start, lo=0, hi=0, label="updater", site=site)
    core.constrain(clock.anchor(b), iv.end, lo=0, hi=0, label="updater", site=site)
    return iv


def _scene_handles(compiler) -> list:
    """The scene's handles in Manim's update order: the objects added before the timeline
    in the order added, then those the timeline names, each family top down (what
    `Compiler._settle_forms` walks)."""
    from palladion.mobject.membership import reachable

    s = compiler.s
    return reachable(list(s._handles) + s._timeline_handles())


def _segments(compiler, clock: _Clock, h) -> list:
    """`(start, end, entries)`: the spans over which one set of `h`'s updaters runs, in
    order, each set in Manim's list order (`entries`: `(key, fn, the add's site)`)."""
    windows = _windows(clock, h)
    if not windows:
        return []
    _refuse_after_morph(compiler, clock, h, windows)
    present = _presence(compiler, clock, h)
    if not present:
        return []
    fn0 = windows[0][1]
    pts = clock.order([START, END] + [p for w in windows for p in w[2:4]] + [p for span in present for p in span],
                      lambda p: f"{_updater_name(fn0)} on {h!r} starts or stops at {p!r}, which the timeline does "
                                "not order against its other points. Anchor each call to the start of an item of "
                                "one Sequential.")

    def index(p):
        return next(k for k, q in enumerate(pts) if clock.same(p, q))

    spans = [(index(a), index(b)) for a, b in present]
    runs = [(key, fn, index(a), index(b), site) for key, fn, a, b, site in windows]
    out: list = []
    for k in range(len(pts) - 1):
        if not any(a <= k < b for a, b in spans):
            continue
        entries = sorted(((key, fn, site) for key, fn, a, b, site in runs if a <= k < b), key=lambda e: e[0])
        if not entries:
            continue
        if out and out[-1][1] is pts[k] and [e[1] for e in out[-1][2]] == [e[1] for e in entries]:
            out[-1] = (out[-1][0], pts[k + 1], entries)
        else:
            out.append((pts[k], pts[k + 1], entries))
    return out


def _windows(clock: _Clock, h) -> list:
    """`(key, fn, start, end, site)` for each span over which one of `h`'s updaters is attached
    and not suspended, from its record (Manim's list as the script's calls leave it)."""
    from fractions import Fraction

    attached: list = []  # [key, fn, opened at or None]
    out: list = []
    suspended = False
    last = START
    for e in h.__dict__.get(_LOG, ()):
        at = START if e.at is None else _Pt(e.at.item, e.at.which)
        if not clock.le(last, at):
            raise UpdaterRefused(f"{h!r}'s updater calls are out of the timeline's order: the call at "
                                 f"{_where(e.site)} is at {at!r}, which the timeline does not place after the call "
                                 f"before it at {last!r}. Write the calls in the order of their points.")
        last = at

        def close(entry, at=at):
            if entry[2] is not None and not clock.same(entry[2], at):
                out.append((entry[0], entry[1], entry[2], at, entry[3]))
            entry[2] = None

        if e.kind == "add":
            keys = [a[0] for a in attached]
            i = len(keys) if e.index is None else max(0, min(e.index if e.index >= 0 else len(keys) + e.index,
                                                              len(keys)))
            lo = keys[i - 1] if i > 0 else Fraction(0)
            hi = keys[i] if i < len(keys) else lo + 2
            attached.insert(i, [(lo + hi) / 2, e.fn, None if suspended else at, e.site])
        elif e.kind == "remove":
            for entry in [a for a in attached if a[1] is e.fn]:
                close(entry)
                attached.remove(entry)
        elif e.kind == "clear":
            for entry in attached:
                close(entry)
            attached = []
        elif e.kind == "suspend" and not suspended:
            suspended = True
            for entry in attached:
                close(entry)
        elif e.kind == "resume" and suspended:
            suspended = False
            for entry in attached:
                entry[2] = at
    for entry in attached:
        if entry[2] is not None:
            out.append((entry[0], entry[1], entry[2], END, entry[3]))
    return out


def _presence(compiler, clock: _Clock, h) -> list:
    """`(on, off)`: where `h` is on Manim's scene list, whose objects alone the scene
    updates: from the scene's start where it was added before the timeline, else from the
    start of an item that introduces it (or the end of one that introduces it then), to the
    end of one that removes it. An owner of `h` that comes or goes is V3's scene list
    (`on_scene`)."""
    from palladion.timeline.animation import Animation

    events = []
    for it in compiler.items:
        if not isinstance(it, Animation):
            continue
        for kind, xs, which in (("on", it.introduces(), "start"),
                                ("on", [x for x, _ in it.introduces_at_end()], "end"),
                                ("off", it.removes(), "end")):
            for x in xs:
                if x is h:
                    events.append((kind, _Pt(clock.outermost_group(it), which)))
                elif any(m is h for m in x.get_family()):
                    raise WAITING["on_scene"](f"whether {h!r} is on Manim's scene list, so that its updaters run, "
                                              f"where {type(it).__name__} brings on or takes off {x!r}, which holds "
                                              "it, waits for V3's scene list (AD14)")
    on = h.node is not None and _top(h.node) == id(compiler.core.root)
    if not events:
        return [(START, END)] if on else []
    ordered: list = []
    for kind, p in events:
        k = 0
        while k < len(ordered) and clock.le(ordered[k][1], p) and not clock.same(ordered[k][1], p):
            k += 1
        if k < len(ordered) and not clock.le(p, ordered[k][1]):
            raise WAITING["on_scene"](f"whether {h!r} is on Manim's scene list at {p!r} waits for V3's scene list "
                                      "(AD14): the timeline does not order its introductions and removals")
        ordered.insert(k, (kind, p))
    out, since = [], START if on else None
    for kind, p in ordered:
        if kind == "on" and since is None:
            since = p
        elif kind == "off" and since is not None:
            if not clock.same(since, p):
                out.append((since, p))
            since = None
    if since is not None:
        out.append((since, END))
    return out


def _emit_segment(compiler, clock: _Clock, h, rank: int, s0: _Pt, s1: _Pt, entries: list, dt: float,
                  pieces: dict, state) -> None:
    """Traces `h`'s updaters in force over [s0, s1) and plans their step clips there,
    split around what suspends `h` (this module's docstring)."""
    fns = [fn for _, fn, _ in entries]
    upd = _updater_name(fns[0])
    sus = [(it, iv) for it, iv in suspenders(compiler, h.node) if not clock.disjoint(it, iv, s0, s1)]
    for it, _ in sus:
        if _is_transform(it):
            _refuse_transform(it, h, upd, entries[0][2])
    live = [(it, iv) for it, iv in sus if _kind(it) == "live"]
    frozen = [(it, iv) for it, iv in sus if _kind(it) == "frozen"]
    plain = trace(fns, h, dt=dt, state=state)
    t = plain
    if live:
        t = trace(fns, h, dt=dt, split=True, state=state)
        under = live[0][0]
        if t.both:
            node, prop, arg_lines, cap_lines = t.both[0]
            raise UpdaterRefused(
                f"{upd} writes {_node_name(node)}'s {prop} through its first parameter (at "
                f"{_lines(arg_lines)}) and through a captured name (at {_lines(cap_lines)}) in one call, while "
                f"{type(under).__name__} at {_where(under.site)} plays on {h!r}: Manim's copies take the first "
                f"write and the object the second. Write {prop} through the updater's first parameter in every "
                "write.")
        parted = _parted(plain, t)
        if parted is not None:
            raise UpdaterRefused(
                f"{upd} does not do the same when its first parameter is {h!r} and when it is a copy of it, as it "
                f"is for each copy {type(under).__name__} at {_where(under.site)} makes while it plays on {h!r}: "
                f"the two traces part at {parted}. Write the updater so that it does the same whether its first "
                f"parameter is {h!r} or a copy of it.")
    family = {id(n) for x in h.get_family() if x.node is not None for n in _subtree(x.node)}
    tops = _tops(compiler)
    for key, w in t.writes.items():
        if _top(w.node) not in tops:  # never on the scene: Manim's write there is never drawn
            continue
        gaps = list(frozen)
        if w.path == "captured" and id(w.node) in family:
            gaps += live
        across = [it for it, iv in sus if not any(it is g for g, _ in gaps)]
        if across and id(w.node) in family and _follows(w.node, w.prop):
            it = across[0]
            raise WAITING["follows"](
                f"{_node_name(w.node)}'s {w.prop} follows an expression and {upd} steps it while "
                f"{type(it).__name__} at {_where(it.site)} suspends it: the compile's hold of a followed property "
                "under a suspension (AD7) overlaps the step clip; leaving a stepped property alone there waits "
                "for V3")
        for a, b in _between(clock, s0, s1, gaps, upd, h):
            _check_writers(compiler, clock, h, w, a, b, gaps, live, upd)
            pieces.setdefault(key, []).append(_Piece(w, a, b, rank, fns))


def _refuse_transform(it, h, upd: str, site) -> None:
    """An updater on a morph's source across its play (AD15): the object becomes the
    morph's result, which no step clip may write (the engine refuses a step clip on a
    Morph, with no author's line)."""
    target = getattr(it, "target_mobject", None)
    cls = type(it).__name__
    facts = (f"{upd}, attached to {h!r} at {_where(site)}, steps {h!r}, which {cls}({h!r}, {target!r}) at "
             f"{_where(it.site)} morphs into its result: the emitter steps no morph's result.")
    if cls in _KEEPS_SUBJECT:
        remedy = f"Write ReplacementTransform({h!r}, {target!r}) and attach {upd} to {target!r} after it."
    else:
        remedy = f"Attach {upd} to {target!r} after {cls}."
    raise UpdaterRefused(f"{facts} {remedy}")


# Morphs whose subject a morph's result draws after the play (the cut's `Transform`, and
# `MoveToTarget`): an updater attached to the subject after the play would step the result.
_KEEPS_SUBJECT = ("Transform", "MoveToTarget")


def _refuse_after_morph(compiler, clock: _Clock, h, windows: list) -> None:
    """An updater attached to the subject of a non-replacing morph after its play: the
    subject is drawn by the morph's result from there, which no step clip may write. Told
    by the tree: the updater's span starts at or after the morph's end (`clock.le`)."""
    from palladion.timeline.animation import Animation

    for it in compiler.items:
        if not isinstance(it, Animation) or type(it).__name__ not in _KEEPS_SUBJECT or it.mobject is not h:
            continue
        for _, fn, start, _, site in windows:
            if clock.le(_Pt(it, "end"), start):
                _refuse_transform(it, h, _updater_name(fn), site)


class _State:
    """The values the emitter steps for a scene's state kept in Python (`trace`'s `state`):
    one tracker per place, on the scene's root for the compile (the transaction takes it
    off again), shared by every updater that reaches the place."""

    def __init__(self, compiler):
        self.c = compiler
        self.made: dict = {}

    def __call__(self, place, label, value):
        got = self.made.get(place)
        if got is None:
            from palladion.mobject.tracker import ValueTracker

            tr = ValueTracker(float(value))
            tr.node.key = None
            self.c.core.root.add(tr.node)
            got = self.made[place] = (tr.node.read("value", 0), tr.node)
        return got


def _follows(node, prop: str) -> bool:
    v = node.stored(prop)
    return any(isinstance(c, Expr) for c in (v if isinstance(v, (tuple, list)) else (v,)))


def _kind(item) -> str:
    from palladion.timeline.composition import AnimationGroup, Succession

    if isinstance(item, AnimationGroup) and not isinstance(item, Succession):
        return "frozen"  # it suspends its members' objects before any member copies them
    return "live"


def _is_transform(item) -> bool:
    from palladion.morph.morphing import Morphing

    return isinstance(item, Morphing) or type(item).__name__.endswith("Transform")


def _between(clock: _Clock, s0: _Pt, s1: _Pt, gaps: list, upd: str, h) -> list:
    """[s0, s1) less each gap's span, as `(start, end)` pieces of positive length the tree
    can see (a piece whose ends it proves one instant is left out)."""
    spans = []
    for it, iv in gaps:
        a, b = _Pt(it, "start", iv), _Pt(it, "end", iv)
        if not (clock.le(s0, a) and clock.le(b, s1)):
            raise UpdaterRefused(
                f"{upd} on {h!r} is attached or removed at a point the timeline does not place outside "
                f"{type(it).__name__} at {_where(it.site)}, which suspends {h!r}. Attach {upd} at the start of "
                f"{type(it).__name__}.")
        spans.append((a, b))
    ordered: list = []
    for a, b in spans:
        k = 0
        while k < len(ordered) and clock.le(ordered[k][1], a):
            k += 1
        if k < len(ordered) and not clock.le(b, ordered[k][0]):
            raise UpdaterRefused(
                f"{h!r} is suspended by two animations the timeline does not order, at {a!r} and "
                f"{ordered[k][0]!r}, while {upd} is attached to it. Write the two in a Sequential.")
        ordered.insert(k, (a, b))
    out, at = [], s0
    for a, b in ordered:
        if not clock.same(at, a):
            out.append((at, a))
        at = b
    if not clock.same(at, s1):
        out.append((at, s1))
    return out


def _check_writers(compiler, clock: _Clock, h, w: Write, a: _Pt, b: _Pt, gaps: list, live: list, upd: str) -> None:
    """An animation that writes what a piece steps, beside it: Manim adds an increment to
    it, and an absolute write of an updater overrides it."""
    for other in compiler.writers(w.node, w.prop):
        if any(other is it or clock.within(other, it) for it, _ in gaps):
            continue
        if clock.le(_Pt(other, "end"), a) or clock.le(b, _Pt(other, "start")):
            continue
        if live:
            if w.incremental:
                raise UpdaterRefused(
                    f"{type(other).__name__} at {_where(other.site)} writes {w.handle!r}'s {w.prop}, which {upd} "
                    f"advances from its own old value each frame while {type(other).__name__} plays: Manim adds "
                    f"the two. Play {type(other).__name__} on {w.handle!r} before {upd} is attached.")
            _live_rule(compiler, other, w.node, w.prop, upd)
        raise WAITING["beside"](
            f"{type(other).__name__} at {_where(other.site)} writes {_node_name(w.node)}'s {w.prop}, which {upd} "
            f"also writes while {type(other).__name__} plays, and no animation suspends {h!r} there: which of the "
            "two the frame shows waits for V3's compile to order an updater beside an animation (AD7)")


def _composed(clock: _Clock, ps: list) -> list:
    """One track's pieces as the step clips they make: pieces of one span from consecutive
    handles in update order are one clip (their steps in sequence, AD13); any other overlap
    is refused."""
    groups: list = []
    for p in ps:
        for g in groups:
            if clock.same(g[0].start, p.start) and clock.same(g[0].end, p.end):
                g.append(p)
                break
        else:
            groups.append([p])
    for i, g in enumerate(groups):
        g.sort(key=lambda p: p.rank)
        ranks = [p.rank for p in g]
        for h_ in groups[i + 1:]:
            if not (clock.le(g[0].end, h_[0].start) or clock.le(h_[0].end, g[0].start)):
                _refuse_two(g[0], h_[0])
        if ranks != list(range(ranks[0], ranks[0] + len(ranks))):
            _refuse_two(g[0], g[-1])
    return groups


def _refuse_two(p: _Piece, q: _Piece) -> None:
    w = p.write
    raise UpdaterRefused(
        f"{_updater_name(p.fns[0])} (on {p.write.handle!r}) and {_updater_name(q.fns[0])} (on {q.write.handle!r}) "
        f"both write {_node_name(w.node)}'s {w.prop} in one frame, and the emitter composes two updaters of one "
        f"property only where they run one after the other over one span. Write {w.prop} of {_node_name(w.node)} "
        "in one updater.")


def _parted(a: Trace, b: Trace) -> str | None:
    """Where trace `b` (the first parameter a copy) parts from `a` (the object itself): the
    first call that differs, else the first write that differs; None where they agree."""
    la = [(name, line) for _, name, line in a.log]
    lb = [(name, line) for _, name, line in b.log]
    for x, y in itertools.zip_longest(la, lb):
        if x != y:
            name, line = x if x is not None else y
            return f"{_where(line)} ({name})"
    keys = set(a.writes) | set(b.writes)
    for key in sorted(keys, key=lambda k: (k[1], k[0])):
        wa, wb = a.writes.get(key), b.writes.get(key)
        if wa is None or wb is None or _shape_of(wa) != _shape_of(wb):
            w = wa or wb
            line = (w.lines or [("<unknown>", 0)])[0]
            return f"{_where(line)} ({_node_name(w.node)}'s {w.prop})"
    return None


def _shape_of(w: Write) -> tuple:
    from palladion.core.nodes import Components, StepState
    from palladion.expr import param

    n = len(w.node._prop(w.prop).neutral)
    value = tuple(param(1 + j) for j in range(n))
    out = w.step(StepState(Components(value), param(n + 2), param(n + 1), param(0)))
    memo: dict = {}
    return tuple(_shape(x, memo) for x in out)


def _shape(e, memo: dict):
    if not isinstance(e, Expr):
        return ("n", float(e).hex() if isinstance(e, (int, float, np.floating, np.integer)) else repr(e))
    got = memo.get(id(e))
    if got is None:
        owner = e.owner
        try:
            hash(owner)
        except TypeError:
            owner = id(owner)
        v = e.value.hex() if isinstance(e.value, float) else e.value
        got = memo[id(e)] = (int(e.op), int(e.type), v, e.index, owner, tuple(_shape(x, memo) for x in e.args))
    return got


def _subtree(n) -> list:
    out, stack = [], [n]
    while stack:
        x = stack.pop()
        out.append(x)
        stack.extend(x.children)
    return out


def _top(n):
    while n.parent is not None:
        n = n.parent
    return id(n)


def _tops(compiler) -> set:
    """The trees whose nodes the compile may write: the scene's and those of the handles
    its timeline names (`Compiler.outside`)."""
    out = {id(compiler.core.root)}
    for x in _scene_handles(compiler):
        if getattr(x, "node", None) is not None:
            out.add(_top(x.node))
    return out


def _lines(lines: list) -> str:
    return ", ".join(dict.fromkeys(_where(x) for x in lines)) or "an unknown line"


__all__ = ["WAITING", "Trace", "UpdaterRefused", "WaitsForV3", "Write", "add_updater", "clear_updaters", "emit",
           "emits", "remove_updater", "resume_updating", "suspend_updating", "suspenders", "trace"]
