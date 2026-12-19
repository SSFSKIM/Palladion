"""The scene's one schedule of its updaters (C3 AD18's seventh condition; V5's M1 page,
`docs/doperpowers/plans/2026-12-12-p1-c3-v5-m1-stepped-bake.md`, section 3): one order, which
the emitter's tracer (`updaters`) and the stepped bake both read, so that the two cannot drift.

It holds head 1's plan: the timeline's points as the tree orders them (`_Pt`, `_Clock`);
each handle's attachment windows and the segments over which one set of its updaters runs,
in Manim's list order (`_timed`, `_windows`, `_segments`), cut to where the handle is on
Manim's scene lists (`_Lists`); the runs in Manim's update order and the place of each
(`Schedule.runs`, `Schedule.place`); the suspensions a run's write is split around (`_gaps`,
`_runs`, `_meets`); where a write is drawn under live plays (`classify`); one writer per
property per frame (`check_writers`); and the wrappers over V3's reads (`suspenders`,
`suspension_spans`, `suspended`, `on_lists`).

What `updaters` keeps is the tracer: what an updater writes and how (`trace`, `Write`), the
trace's refusals, the checks of what another node draws, and the step-clip writer (`emit`),
which reads every interval, order and split from here. The rules this module applies are
stated in `updaters`' docstring.

Not built yet (head 2's later cuts): the producer of Manim's calls per frame, their `dt`,
phase and side of a boundary body (`Schedule.calls`, `Schedule.boundaries`), a run's solved
frames, and the frame-clock option ("exact" or "manim"). `Schedule.clock` is, until then, the
tree's `_Clock`."""

from __future__ import annotations

import functools
import weakref
from dataclasses import dataclass
from fractions import Fraction
from typing import TYPE_CHECKING, NamedTuple

if TYPE_CHECKING:
    from .updaters import Write

# -- V3's reads: the seams the schedule asks ----------------------------------------------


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
    from .updaters import WAITING, _node_name

    raise WAITING["suspenders"](f"this compile has no read of which items suspend {_node_name(node)} and over "
                                "what span (Compiler.suspenders)")


def suspension_spans(compiler, node, prop=None) -> list:
    """`(items, interval)` for each span over which Manim's suspension holds `node`'s
    updaters, clustered as the compile's freeze clusters (`items` a tuple of the items it
    stands for): V3's `Compiler.suspension_spans(node, prop=None)`, every suspending leaf
    of a frame or more that holds the node, those writing `prop` included, less those
    declared `live` for `node.prop`. A step clip of `node.prop` is split around them.
    Asked in the emit phase only, and only of a write that some suspension splits (`updaters`'
    docstring); answered here only where nothing names the node."""
    read = getattr(compiler, "suspension_spans", None)
    if read is not None:
        return list(read(node, prop))
    if not _named_by_any(compiler, node):
        return []
    from .updaters import WAITING, _node_name

    raise WAITING["suspension_spans"](f"this compile has no read of the spans over which Manim's suspension holds "
                                      f"{_node_name(node)}, which its step clip of {prop} is split around "
                                      "(Compiler.suspension_spans)")


def suspended(compiler, item) -> list:
    """Every node `item` suspends and what those draw: V3's `Compiler.suspended(item)`, for
    a group the whole group's family less every `Succession`'s members. Asked only of an
    item `suspenders` or `suspension_spans` gave (a lagged group, never its member): the
    animated family against which a write under a live play is told live or frozen."""
    read = getattr(compiler, "suspended", None)
    if read is not None:
        return list(read(item))
    from .updaters import WAITING, _play, _where

    raise WAITING["suspended"](f"this compile has no read of which nodes {_play(item)} at {_where(item.site)} "
                               "suspends (Compiler.suspended)")


# The scene-list model's read: V3's types (`palladion.timeline.listpresence`). `Edge.child` is
# the root child as B2 flattens the root (`Compiler.root_child`).
from palladion.timeline.listpresence import STOPPED, Edge, ModelStops, OnLists, Span  # noqa: E402,F401


def on_lists(compiler, handle) -> OnLists:
    """Where `handle` is on Manim's scene lists, from V3's scene-list model (`OnLists`):
    `Compiler.on_lists(handle)`, callable from `_plan` on, never raising. Manim calls no
    updater of an object off its lists."""
    read = getattr(compiler, "on_lists", None)
    if read is not None:
        return read(handle)
    from .updaters import WAITING

    raise WAITING["on_lists"](f"this compile has no read of where {handle!r} is on Manim's scene lists "
                              "(Compiler.on_lists, a read of its scene-list model)")


def _named_by_any(compiler, node) -> bool:
    """Whether an animation of the timeline names `node`, or a node that draws it, among
    its subjects (a group's explicit `group` included)."""
    from palladion.timeline.animation import Animation

    from .updaters import _UpdaterItem

    chain = set()
    n = node
    while n is not None:
        chain.add(id(n))
        n = n.parent
    for it in compiler.items:
        if not isinstance(it, Animation) or isinstance(it, _UpdaterItem):  # an item of ours suspends nothing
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


# -- points of the timeline ----------------------------------------------------------------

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
        self._windows: dict = {}  # id(item) -> (start, end) (`_window`)
        self._leaf = {id(a): iv for a, iv in getattr(compiler, "leaves", ())}  # a leaf's own beat
        self._branched: dict = {}  # id(group) -> its `_branches()`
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
        """`pt`'s time in seconds where the tree alone fixes it, else None (`_window`)."""
        from palladion.timeline.animation import played

        if pt.item is None:
            return Fraction(0) if pt.which == "start" else self.length(self.root)
        start, end = self._window(played(pt.item))
        return start if pt.which == "start" else end

    def start_of(self, x):
        from palladion.timeline.animation import played

        return self._window(played(x))[0]

    def _window(self, x) -> tuple:
        """`x`'s start and end in seconds, each None where the tree does not fix it, both
        where the compile places `x`: a member a lagged group plays on an interval of its
        own on the outermost group's frames (`member_span`); a `Succession`'s member on the
        Succession's frame bounds (`Succession.clock`, from which the compile lays its
        members and `remapped` takes its spans), a Succession a lagged group holds at its
        lag rounded to a frame (`_lag`); any other member of a linear lagged group on its
        group's clock (`_clock_length`), so a nested group's retiming reaches its members; a
        child of a `Sequential` or a `Parallel` after its siblings."""
        got = self._windows.get(id(x))
        if got is None:
            got = self._windows[id(x)] = self._place(x)
        return got

    def _place(self, x) -> tuple:
        from palladion.core import timing as T
        from palladion.rate import linear
        from palladion.timeline.animation import Parallel, Sequential
        from palladion.timeline.composition import AnimationGroup, Succession

        none = (None, None)
        if x._at is not None:
            return none
        p = self.parent.get(id(x))
        if p is None:
            return (Fraction(0), self.length(x)) if x is self.root else none
        frame = self._frame()
        span = self.c.member_span.get(id(x))
        if span is not None:  # (first frame, end frame) on the outermost group's clock
            g0 = self._window(self.c.member_group[id(x)])[0]
            return none if g0 is None else (g0 + span[0] * frame, g0 + span[1] * frame)
        at = self._window(p)[0]
        kids = self._children(p)
        i = next((k for k, y in enumerate(kids) if y is x), None)
        if at is None or i is None:
            return none
        if isinstance(p, Sequential):
            before = [self.length(y) for y in kids[:i]]
            if any(n is None or y._at is not None for n, y in zip(before, kids)):  # a pin's hold: not fixed
                return none
            start = at + sum(before, Fraction(0))
        elif isinstance(p, Parallel):
            start = at
        elif isinstance(p, Succession):
            _, bounds = p.clock(self.c.core.frame)
            return at + bounds[i] * frame, at + bounds[i + 1] * frame
        elif isinstance(x, Succession) and isinstance(p, AnimationGroup):
            g, lag = self._lag(x)
            g0 = None if g is None else self._window(g)[0]
            if g0 is None:
                return none
            start = g0 + lag
        elif isinstance(p, AnimationGroup) and p.rate_func is linear and getattr(p, "timings", None):
            whole, n = T.to_flicks(Fraction(p.max_end_time)), self._clock_length(p)
            if n is None or not whole:
                return none
            s, e = (T.to_flicks(Fraction(v)) for v in p.timings[i])
            return at + n * s / whole, at + n * e / whole
        else:
            return none
        n = self.length(x)
        return start, None if n is None else start + n

    def _frame(self) -> Fraction:
        from palladion.core import timing as T

        return Fraction(self.c.core.frame, T.FLICKS_PER_SECOND)

    def _outermost(self, x):
        """The outermost lagged group (not a `Succession`) above `x`, which the compile lays
        as one leaf and its branches, else None."""
        from palladion.timeline.composition import AnimationGroup, Succession

        g, p = None, self.parent.get(id(x))
        while isinstance(p, AnimationGroup) and not isinstance(p, Succession):
            g, p = p, self.parent.get(id(p))
        return g

    def _lag(self, su) -> tuple:
        """`(group, lag)`: the outermost lagged group that holds `Succession` `su` and the
        offset in seconds the compile starts `su` at from the group's start (its start on
        the group's clock, rounded to a frame, as `lagged_with_branches` rounds it)."""
        from palladion.core import timing as T

        g = self._outermost(su)
        found = next(((s, e) for y, s, e in self._branches(g) if y is su), None) if g is not None else None
        if found is None:
            return None, None
        M, R, f = float(g.max_end_time), float(g.run_time), self.c.core.frame
        flicks = T.to_flicks(float(found[0]) / M * R if M else 0.0)
        return g, (2 * flicks + f) // (2 * f) * self._frame()

    def _branches(self, g) -> list:
        got = self._branched.get(id(g))
        if got is None:
            got = self._branched[id(g)] = g._branches()
        return got

    def _clock_length(self, g):
        """The length in seconds of the clock lagged group `g` plays its members on: its own
        beat where the compile lays it as a leaf (`fixed_flicks`), else its window's."""
        from palladion.core import timing as T

        iv = self._leaf.get(id(g))
        flicks = self.c.fixed_flicks.get(id(iv)) if iv is not None else None
        if flicks is not None:
            return Fraction(flicks, T.FLICKS_PER_SECOND)
        at, end = self._window(g)
        return None if at is None or end is None else end - at

    def length(self, x):
        """`x`'s length in seconds where the tree fixes it, as the compile lays it: a leaf's
        fixed beat (`fixed_flicks`), a `Succession`'s whole frames, and a lagged group with
        branches to the end of the last (its beat on its clock's whole frames, a member on
        an interval of its own, a Succession at its lag). None for a `Sequential` or
        `Parallel` with a pinned child (`.at`): the implicit hold before the pin, which the
        solve sizes (the compile's module docstring), can lengthen it, so no order is taken
        as proved from it (the hold checks set the tree's times against the solved frames, or cannot
        tell)."""
        from palladion.core import timing as T
        from palladion.timeline.animation import Animation, Parallel, Sequential, played
        from palladion.timeline.composition import AnimationGroup, Succession

        x = played(x)
        if x._until is not None:
            return None
        if isinstance(x, (Sequential, Parallel)):
            kids = self._children(x)
            if any(y._at is not None for y in kids):  # its implicit hold, which the solve sizes, ends it
                return None
            parts = [self.length(y) for y in kids]
            if any(n is None for n in parts):
                return None
            if isinstance(x, Sequential):
                return sum(parts, Fraction(0))
            return max(parts, default=Fraction(0))
        if isinstance(x, Animation):
            n = getattr(x, "length", None)
            if n is None or n[0] != "fixed":
                return None
            if isinstance(x, Succession):
                N, _ = x.clock(self.c.core.frame)
                return N * self._frame()
            iv = self._leaf.get(id(x))
            flicks = self.c.fixed_flicks.get(id(iv)) if iv is not None else None
            out = Fraction(T.to_flicks(n[1]) if flicks is None else flicks, T.FLICKS_PER_SECOND)
            if isinstance(x, AnimationGroup) and iv is not None:  # its branches end within its interval
                for y, _, _ in self._branches(x):
                    if isinstance(y, Succession):
                        _, lag = self._lag(y)
                        ends = None if lag is None else lag + self.length(y)
                    else:
                        span = self.c.member_span.get(id(y))
                        ends = None if span is None else span[1] * self._frame()
                    if ends is not None:
                        out = max(out, ends)
            return out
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
        """`pts` from first to last, each instant once; an `AssertionError` (`why(p)`) where
        the tree does not order two."""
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
                raise AssertionError(why(p))
            out.insert(k, p)
        return out



# -- the table: the runs and the rows the tracer plans on them -------------------------------

@dataclass
class _Piece:
    write: Write
    start: _Pt
    end: _Pt
    rank: int
    fns: list  # the updaters traced together (for messages)
    h: object = None  # the handle they are attached to


@dataclass
class _Planned:
    """One write of one span's segment, as the plan leaves it for `emit`."""

    write: Write
    h: object  # the handle whose updaters wrote it
    start: _Pt
    end: _Pt
    rank: int
    fns: list
    splits: list  # (item, interval): the suspensions the clip is split around, over their spans
    dropped: list  # (item, interval): live plays whose clone's write is dropped: split over the item's own
    live: list  # (item, interval): the live plays on `h` over the segment
    stateful: bool = False  # `_stateful`: a read of what another node draws is refused (`_check_drawn`)
    site: object = None  # where the updater was attached



# -- the calls: what Manim calls at a frame (section 3.1's `Schedule.calls`) ------------------

# The phase of a call, named by the release's call site (one spelling for both producers).
FRAME = "frame"  # a frame's `update_to_time`: an item's copies, then the scene's pass
FINISH_RESUME = "finish_resume"  # a finish's `resume_updating` (`update(dt=0)` on the family)
AFTER_LOOP = "after_loop"  # `play_internal`'s `update_mobjects(0)` after the frame loop
WAIT_ENTRY = "wait_entry"  # a non-static wait's `update_mobjects(dt=0)` in `compile_animation_data`
BODY_RESUME = "body_resume"  # a body item's `resume_updating`
CALL_UPDATER = "call_updater"  # a body item's `add_updater(call_updater=True)`
FIRST_FRAME = "first_frame"  # the call at a run's first frame, at dt 0 (`update_to_time(0)`; a bake's j = 0)
PHASES = (FRAME, FINISH_RESUME, AFTER_LOOP, WAIT_ENTRY, BODY_RESUME, CALL_UPDATER, FIRST_FRAME)

# The copies a play makes of a member, which a call can be bound to (`CopyRef.kind`): Manim's
# `starting_mobject`, `target_mobject` and `target_copy`; `Write`'s `outline` (`DrawBorderThenFill`);
# `FadeTransform`'s `ending_mobject`.
COPY_KINDS = ("start", "target", "target_copy", "outline", "ending")


@dataclass(frozen=True, eq=False)
class CopyRef:
    """A live copy a call is bound to: `play`'s copy of kind `kind` (its starting copy, its
    target, its target's copy, `Write`'s outline or `FadeTransform`'s ending copy) of
    `member`'s family; `path` the member inside that copy
    (indices down its members), or None for the copy itself."""

    play: object
    member: object
    kind: str
    path: tuple | None = None

    def __post_init__(self):
        if self.kind not in COPY_KINDS:
            raise ValueError(f"CopyRef.kind is one of {COPY_KINDS}, not {self.kind!r}")


@dataclass(frozen=True, eq=False)
class Call:
    """One call of one of a run's updaters: `dt`, Manim's double, or None for an updater that
    takes no dt (Manim calls it as `fn(m)`); `bound`, what the call is bound to (the run's
    handle, or a `CopyRef`); `phase`, the release's call site (`PHASES`); `side`, at a
    boundary, the side of the body it falls on ("before" or "after"), else None; `key`, the
    updater's key as `Run.entries` gives it (a handle's two updaters are two calls); `seq`, the
    call's place among every call of its frame, across all runs (`Schedule.frame_calls`);
    `maker`, under Manim's frame clock, the root child index of the body item that makes the
    call (`calls.Record.maker`)."""

    dt: float | None
    bound: object
    phase: str
    side: str | None = None
    key: object = None
    seq: int = 0
    maker: int | None = None

    def __post_init__(self):
        if self.phase not in PHASES:
            raise ValueError(f"Call.phase is one of {PHASES}, not {self.phase!r}")
        if self.side not in (None, "before", "after"):
            raise ValueError(f"Call.side is 'before', 'after' or None, not {self.side!r}")


@dataclass(eq=False)
class Run:
    """One run of a handle's updaters: the set in force from `start` to `end` (a segment,
    `_segments`), `entries` `(key, fn, the attachment's site)` in Manim's list order, at
    `place` in the frame's update order (`Schedule.place`); `lists`, the handle's windows as
    they are cut to Manim's scene lists (`_Lists`), shared by the handle's runs."""

    handle: object
    start: _Pt
    end: _Pt
    entries: list
    place: int
    lists: _Lists


class Schedule:
    """One compile's schedule (head 1's plan): `clock`, the timeline's points as the tree
    orders them, with every updater item checked to stand where it may (`_placed`) and each
    handle's attachments, removals and suspensions in order (`_timed`); the runs in Manim's
    update order (`produce`, `runs`); `planned`, each traced write's row (`_Planned`),
    which the tracer adds as it traces each run. The tracer's payload, carried from the
    plan phase to the emit phase: `admission`, what clause 4 reads again once the clips are
    written (`updaters._Admission`), and `refused`, a refusal the plan made, raised once the
    admission has finished (`updaters.emit`); a refused plan is `Schedule.refusal`."""

    def __init__(self, compiler, items, handles, admission=None):
        self.compiler = compiler
        self.clock = _Clock(compiler)
        for it in items:
            _placed(self.clock, it)
        self.timed = _timed(self.clock, handles, compiler.frame_clock == "manim")
        self.planned: list = []
        self.ranks: dict = {}  # id(handle) -> its place
        self.made: list = []  # the runs produced so far, in order
        self.admission = admission
        self.refused: Exception | None = None

    @classmethod
    def refusal(cls, admission, refused: Exception) -> Schedule:
        """A plan that refused (`refused`): no clock and no runs, only the admission, which
        the emit phase reads before it raises the refusal."""
        out = cls.__new__(cls)
        out.compiler, out.clock, out.timed, out.planned, out.ranks, out.made = None, None, {}, [], {}, []
        out.admission, out.refused = admission, refused
        return out

    def produce(self, handles):
        """Each handle's runs in Manim's update order (`handles`, as the compile hands them),
        each handle's in time order. A handle's segments are cut when its turn comes, so a
        refusal of an earlier handle's trace is raised before a later handle's are asked.
        Every handle with a run takes a place, whatever its updaters write."""
        compiler, clock = self.compiler, self.clock
        for h in handles:
            events = self.timed.get(id(h))
            if not events:
                continue
            segments, windows = _segments(compiler, clock, h, events)
            lists = _Lists(compiler, clock, h, windows)
            for seg_start, seg_end, entries in segments:
                self.ranks.setdefault(id(h), len(self.ranks))
                run = Run(h, seg_start, seg_end, entries, self.ranks[id(h)], lists)
                self.made.append(run)
                yield run

    def runs(self) -> list:
        """The runs produced, in Manim's update order."""
        return list(self.made)

    def place(self, run: Run) -> int:
        """`run`'s place in the frame's update order: its handle's, one per handle in update
        order. The step clip's `Updater` key derives from it."""
        return run.place

    @property
    def frame_clock(self) -> str:
        """The scene's frame clock, "exact" (the default) or "manim" (`Scene(frame_clock=...)`)."""
        return "manim" if self.compiler.frame_clock == "manim" else "exact"

    @property
    def rate(self) -> Fraction:
        """The scene's frame rate, in frames a second."""
        from palladion.core import timing as T

        return Fraction(T.FLICKS_PER_SECOND, self.compiler.core.frame)

    def frames(self, run: Run) -> tuple[int, int]:
        """`run`'s first and last frame `(f0, f1)`, solved: on the default clock from the
        build's solver (`Compiler.require_solve`, then `solved_frame` of each end's point),
        never from the windows route. Asked once the run's points are on the core (the plan
        phase on)."""
        if self.frame_clock == "manim":
            from . import calls

            return calls.run_frames(self, run)
        c = self.compiler
        c.require_solve()
        return self._frame_of(run.start), self._frame_of(run.end)

    def _frame_of(self, pt: _Pt) -> int:
        c = self.compiler
        if pt.iv is not None:
            return c.solved_frame(pt.iv, pt.which)
        if pt.item is None:
            return c.solved_frame(c.core.timeline, pt.which)
        return c.solved_frame(pt.item, pt.which)

    def frame_calls(self, frame: int, windows: dict | None = None) -> list:
        """Every `(run, call)` Manim makes at `frame`, in `seq` order. Under Manim's frame clock
        the producer's (`calls.produce_frame`, the release's order executed). On the default
        clock, each run's updaters in Manim's list order, one call each, the runs in place
        order within each phase: first the frame's step of every run over (f0, f1] at the frame
        period, then the call at the first frame f0 of every run starting there, at dt 0 (every
        updater of a bake scene takes it, M1's acceptance 18), so a starting run's first call
        sees what the runs ending at that frame left; none outside [f0, f1]. Before both, at
        frame 0 (side "before"), the calls the script made before the first play, as Manim's
        frame clock gives them (`_line_calls`). `windows` (`id(run)` -> its first and last
        frame, or None for none) stands in for a run's solved frames on the default clock: its
        window cut to Manim's scene lists (the bake's, `bake._cuts`)."""
        if self.frame_clock == "manim":
            from . import calls

            return calls.produce_frame(self, frame)
        from .updaters import _takes_dt

        period = self.compiler.core.frame / _flicks_per_second()
        out: list = self._line_calls() if frame == 0 else []
        for phase in (FRAME, FIRST_FRAME):
            for run in self.made:
                got = windows.get(id(run), ()) if windows is not None else ()
                if got is None:
                    continue
                f0, f1 = got or self._frames_of(run)
                if not (f0 < frame <= f1 if phase == FRAME else frame == f0):
                    continue
                dt = period if phase == FRAME else 0.0
                for key, fn, _ in run.entries:
                    out.append((run, Call(dt if _takes_dt(fn) else None, run.handle, phase, None, key, len(out))))
        return out

    def _line_calls(self) -> list:
        """The calls the script made before the first play, at frame 0, side "before": each
        `add_updater(..., call_updater=True)` (CALL_UPDATER) and each `resume_updating()`'s
        update of every updater then attached on its handle and, recursive, its members
        (BODY_RESUME), in the script's order across handles (`_Event.n`), each keyed to the
        run of its handle that starts at frame 0 and holds the updater (none where none
        does: an updater removed before the timeline). Made at the line where they could be
        (`updaters._call_now`); the bake makes the ones left pending."""
        from .updaters import _events, _resume_calls, _takes_dt

        starting = [r for r in self.made if self._frames_of(r)[0] == 0]
        handles = {id(r.handle): r.handle for r in starting}
        evs = sorted(((e.n, j, k, h, e) for j, h in enumerate(handles.values()) for k, e in enumerate(_events(h))
                      if not e.item), key=lambda x: x[:3])
        out: list = []
        attached: dict = {}
        resumed: set = set()
        for n, _, _, h, e in evs:
            fns = attached.setdefault(id(h), [])
            if e.kind == "add":
                fns.append(e.fn) if e.index is None else fns.insert(e.index, e.fn)
                if e.call:
                    self._line_call(out, starting, h, e.fn, CALL_UPDATER, _takes_dt)
            elif e.kind == "remove":
                attached[id(h)] = [f for f in fns if not f == e.fn]
            elif e.kind == "clear":
                attached[id(h)] = []
            elif e.kind == "resume" and n not in resumed:  # one call of Manim's recursive method, in its order
                resumed.add(n)
                top = e.top if e.top is not None else h
                for x, fn in _resume_calls(top, e.recursive, lambda x: x.submobjects,
                                           lambda x: list(attached.get(id(x), ()))):
                    self._line_call(out, starting, x, fn, BODY_RESUME, _takes_dt)
        return out

    def _line_call(self, out: list, starting: list, h, fn, phase: str, takes_dt) -> None:
        for r in starting:
            if r.handle is h:
                for key, f, _ in r.entries:
                    if f is fn:
                        out.append((r, Call(0.0 if takes_dt(fn) else None, h, phase, "before", key, len(out))))
                        return

    def calls(self, run: Run, frame: int) -> list:
        """Manim's calls of `run`'s updaters at `frame`, in order (`Call`): `frame_calls`
        filtered to `run`."""
        return [c for r, c in self.frame_calls(frame) if r is run]

    def _frames_of(self, run: Run) -> tuple[int, int]:
        got = self.__dict__.setdefault("_run_frames", {}).get(id(run))
        if got is None:
            got = self.__dict__["_run_frames"][id(run)] = self.frames(run)
        return got


def _flicks_per_second() -> int:
    from palladion.core import timing as T

    return T.FLICKS_PER_SECOND


# The schedule of each compile, from the plan phase to the emit phase (the compile's two hooks).
_PLANS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def schedule(compiler) -> Schedule | None:
    """`compiler`'s schedule, from the plan phase (`updaters.plan`) until the emit phase takes
    it; None where the scene has no updaters."""
    return _PLANS.get(compiler)


# -- attachment windows, segments and the cut to the scene's lists ----------------------------

def _placed(clock: _Clock, it, error=None) -> None:
    """An item of an instant between two plays (an updater item, `Remove`) stands only as a
    child of the scene's root `Sequential`; refused otherwise, with `error` (else
    `UpdaterRefused`)."""
    _placed_under(clock.root, clock.parent.get(id(it)), it, error)


def _placed_under(root, p, it, error=None) -> None:
    """`_placed` of `it`, whose parent in the tree is `p` (None for the root), `root` the
    timeline's root as played: read off a `_Clock`, or off the compiler's own index of the
    tree (`Compiler.places`) where none is at hand (`Remove`'s: one lookup, no walk)."""
    from palladion.timeline.animation import Sequential

    from .updaters import UpdaterRefused, _where

    if it._at is not None or it._until is not None:
        fact = f"is placed with .{'at' if it._at is not None else 'until'}"
    elif it is root:
        fact = "is the scene's whole timeline"
    elif p is not root:
        fact = f"stands inside {type(p).__name__} at {_where(p.site)}"
    elif not isinstance(root, Sequential):
        fact = f"stands inside {type(root).__name__} at {_where(root.site)}, the scene's root"
    else:
        return
    raise (error or UpdaterRefused)(f"{it._text()} at {_where(it.site)} {fact}. Put {it._text()} between two "
                                    "children of the scene's root Sequential.")


def _timed(clock: _Clock, handles, manim: bool = False) -> dict:
    """`id(handle)` -> `(event, point)` for every attachment, removal and suspension of the
    handle's updaters, in order: its own calls at the scene's start, in the script's order,
    then the timeline's items in the root `Sequential`'s order, an `AddUpdater` or a
    `ResumeUpdating` at the start of the next child of positive length, a removal or a
    `SuspendUpdating` at the end of the previous one (the last three on the family where
    `recursive`). Under Manim's frame clock (`manim`), a child of positive length also resumes
    the family of each object its suspending animations resume as they finish
    (`calls.finish_resumed`), placed at the child's start: the play holds that family
    suspended until then, so no call of it falls between."""
    from palladion.timeline.animation import Sequential

    from . import calls
    from .updaters import _Event, _UpdaterItem, _events, _family

    out: dict = {}
    for h in handles:
        for e in _events(h):
            out.setdefault(id(h), []).append((e, START))
    kids = clock._children(clock.root) if isinstance(clock.root, Sequential) else []
    for i, k in enumerate(kids):
        if not isinstance(k, _UpdaterItem):
            if manim and clock.length(k) != 0:
                event = _Event("resume", item=True)
                for h in calls.finish_resumed(k):
                    out.setdefault(id(h), []).append((event, _Pt(k, "start")))
            continue
        if k.kind in ("add", "resume"):
            y = next((y for y in kids[i + 1:] if clock.length(y) != 0), None)
            at = END if y is None else _Pt(y, "start")
        else:
            y = next((y for y in reversed(kids[:i]) if clock.length(y) != 0), None)
            at = START if y is None else _Pt(y, "end")
        event = _Event(k.kind, k.update_function, k.index, k.site, item=True)
        for h in _family(k.mobject, k.recursive) if k.kind in ("clear", "suspend", "resume") else [k.mobject]:
            out.setdefault(id(h), []).append((event, at))
    return out


def _segments(compiler, clock: _Clock, h, timed: list) -> list:
    """`(start, end, entries)`: the spans over which one set of `h`'s updaters runs, in
    order, each set in Manim's list order (`entries`: `(key, fn, the attachment's site)`),
    and the attachment windows they are cut from (`_windows`)."""
    windows = _windows(clock, timed)
    if not windows:
        return [], []
    # Every point is the scene's start or end or an edge of a child of the root Sequential
    # (`_placed`), which the tree orders: a point it does not is this module's error.
    pts = clock.order([START, END] + [p for w in windows for p in w[2:4]],
                      lambda p: f"the updaters of {h!r}: the timeline does not order {p!r} against the scene's "
                                "other points of attachment, which stand between children of its root Sequential")

    def index(p):
        return next(k for k, q in enumerate(pts) if clock.same(p, q))

    runs = [(key, fn, index(a), index(b), site, j) for j, (key, fn, a, b, site, _) in enumerate(windows)]
    out: list = []
    last = None  # the windows in force over the segment `out[-1]`
    for k in range(len(pts) - 1):
        here = [r for r in runs if r[2] <= k < r[3]]
        if not here:
            last = None
            continue
        entries = sorted(((key, fn, site) for key, fn, _, _, site, _ in here), key=lambda e: e[0])
        ws = frozenset(r[5] for r in here)
        # one segment only over the same attachment windows: a clear and a reattachment at one
        # point are two windows, so each segment lies inside a window of each of its updaters
        if out and out[-1][1] is pts[k] and ws == last:
            out[-1] = (out[-1][0], pts[k + 1], entries)
        else:
            out.append((pts[k], pts[k + 1], entries))
        last = ws
    return out, windows


class _Lists:
    """Where `h` is on Manim's scene lists (`on_lists`, asked once, and only for a write the
    lists can show: a stateful one, clause 5), as each of its attachment windows is cut to them: one that
    meets no known span emits nothing (never on, or attached wholly while off); one that
    meets one steps over the two's intersection; one that meets two covers a return,
    refused. Where the model stops before `h` first comes on, a call on the handle is
    refused and an `AddUpdater` item is taken where it stands; a span still open at the stop
    runs to the window's end, and an object that left before the stop is off from its exit
    (the named differences past a stop)."""

    def __init__(self, compiler, clock: _Clock, h, windows: list):
        self.c, self.clock, self.h, self.windows = compiler, clock, h, windows
        self.got = None
        self.cuts: dict = {}

    def cut(self, fn, s0: _Pt, s1: _Pt):
        """[s0, s1), a segment of `fn`'s window, cut to the lists: `(start, end)`, or None."""
        clock = self.clock
        w = next((w for w in self.windows if w[1] is fn and clock.le(w[2], s0) and clock.le(s1, w[3])), None)
        if w is None:  # not reached (`_segments`): the segment itself cut to the lists, never the whole span
            got = self._window((None, fn, s0, s1, next((x[4] for x in self.windows if x[1] is fn), None), True))
        else:
            if id(w) not in self.cuts:
                self.cuts[id(w)] = self._window(w)
            got = self.cuts[id(w)]
        if got is None:
            return None
        start = got[0] if clock.le(s0, got[0]) else s0
        end = got[1] if clock.le(got[1], s1) else s1
        return None if clock.le(end, start) else (start, end)

    def on_over(self, a: _Pt, b: _Pt) -> bool:
        """Whether `h` is proved on the lists over [a, b) (one span of the model's covers it; a
        span open at the model's stop runs to the scene's end, as `cut` takes it)."""
        clock = self.clock
        if clock.le(b, a):
            return True
        if self.got is None:
            self.got = on_lists(self.c, self.h)
        return any(clock.le(_edge_pt(self.c, x.on), a) and clock.le(b, _edge_pt(self.c, x.off) if _is_edge(x.off)
                                                                     else END) for x in self.got.spans)

    def meets(self, a: _Pt, b: _Pt) -> bool:
        """Whether a span of `h` on the lists is proved to overlap [a, b) (as `on_over` reads
        the spans)."""
        clock = self.clock
        if self.got is None:
            self.got = on_lists(self.c, self.h)
        for x in self.got.spans:
            on, off = _edge_pt(self.c, x.on), _edge_pt(self.c, x.off) if _is_edge(x.off) else END
            lo = a if clock.le(on, a) else on if clock.le(a, on) else None
            hi = b if clock.le(b, off) else off if clock.le(off, b) else None
            if lo is not None and hi is not None and clock.le(lo, hi) and not clock.same(lo, hi):
                return True
        return False

    def stranded(self, fn, s0: _Pt, s1: _Pt):
        """For a stateless write of `fn` over [s0, s1): `(the window's end, what follows)` where
        [s0, s1) ends `fn`'s window before the scene's end, `h` is not proved on the lists over
        the window's last frame, and it may come on after it (`what follows` the span it comes
        on with, or the model's stop); None otherwise."""
        clock = self.clock
        w = next((w for w in self.windows if w[1] is fn and clock.le(w[2], s0) and clock.le(s1, w[3])), None)
        if w is None or not clock.same(s1, w[3]) or clock.same(w[3], END):
            return None
        if self.got is None:
            self.got = on_lists(self.c, self.h)
        end = w[3]
        spans = [(_edge_pt(self.c, x.on), _edge_pt(self.c, x.off) if _is_edge(x.off) else END, x)
                 for x in self.got.spans]
        if any(clock.le(on, end) and not clock.same(on, end) and clock.le(end, off) for on, off, _ in spans):
            return None
        after = next((x for _, off, x in spans if not clock.le(off, end)), None)
        if after is not None:
            return end, after
        return (end, self.got.stop) if self.got.stop is not None else None

    def _window(self, w):
        clock, h = self.clock, self.h
        if self.got is None:
            self.got = on_lists(self.c, h)
        got = self.got
        _, fn, a, b, site, by_item = w
        spans = [(_edge_pt(self.c, x.on), _edge_pt(self.c, x.off) if _is_edge(x.off) else END, x) for x in got.spans]
        met = [(on, off, x) for on, off, x in spans if not (clock.le(b, on) or clock.le(off, a))]
        if len(met) >= 2:
            _refuse_return(clock, h, fn, site, by_item, met[0][2], met[1][2], met[-1][2])
        if met:
            on, off, _ = met[0]
            start = on if clock.le(a, on) else a
            end = off if clock.le(off, b) else b
            return None if clock.same(start, end) else (start, end)
        if got.stop is not None and not spans:  # the model stops before `h` first comes on
            if not by_item:
                _refuse_stopped(h, fn, site, got.stop)
            return a, b
        return None


def _is_edge(off) -> bool:
    """Whether a span's `off` is an edge: None is the scene's end, and anything else that is
    not an `Edge` (`STOPPED`, whoever's) a span open at the model's stop."""
    return off is not None and hasattr(off, "item") and hasattr(off, "at")


def _edge_pt(compiler, e: Edge) -> _Pt:
    """The point an `Edge` names, at its item's edge as named: "begin" and "setup" (a
    `Succession` member's start as the Succession plays it) its start, "end" its end; the
    root item's begin the scene's start. The read names played stand-ins (`played`), never
    a wrapper: the root is compared as played, and every item taken as given."""
    from palladion.timeline.animation import played

    root = getattr(compiler, "root_item", None)
    if root is not None and e.item is played(root):
        return START if e.at != "end" else END
    return _Pt(e.item, "end" if e.at == "end" else "start")


def _edge_text(e: Edge) -> str:
    from .updaters import _play, _where

    what = {"begin": "the start", "setup": "the set-up", "end": "the end"}[e.at]
    return f"{what} of {_play(e.item)} at {_where(e.item.site)}"


def _refuse_stopped(h, fn, site, stop) -> None:
    from .updaters import ITEMS, UpdaterRefused, _code_name, _updater_name, _where

    upd, code = _updater_name(fn), _code_name(fn)
    raise UpdaterRefused(
        f"{upd}, attached to {h!r} at {_where(site)}, starts in Manim when {h!r} first comes on the scene, and the "
        f"scene-list model stops before that ({stop.fact}), so this build cannot place it. Write "
        f"{ITEMS['add']}({h!r}, {code}) before the child of the scene's root Sequential that brings {h!r} on, in "
        f"place of {h!r}.add_updater({code}) at {_where(site)}.")


def _refuse_return(clock: _Clock, h, fn, site, by_item, first: Span, second: Span, last: Span) -> None:
    from palladion.timeline.animation import played

    from .updaters import ITEMS, UpdaterRefused, _code_name, _play, _updater_name, _where

    # The remedy's place: the child of the root `Sequential` that holds the returning edge's
    # child (`Edge.child` is the flattened root child, which can stand inside a nested
    # `Sequential`, where no updater item may stand: `_placed`).
    back, root = played(last.on.child), played(clock.root)
    while (p := clock.parent.get(id(back))) is not None and played(p) is not root:
        back = played(p)
    upd, code = _updater_name(fn), _code_name(fn)
    written = f"{ITEMS['add']}({h!r}, {code})" if by_item else f"{h!r}.add_updater({code})"
    raise UpdaterRefused(
        f"{upd}, attached to {h!r} at {_where(site)}, covers {h!r} leaving the scene at {_edge_text(first.off)} and "
        f"coming back at {_edge_text(second.on)}: Manim calls {upd} while {h!r} is on, not while it is off, and again "
        "from the return with the state it had when it left. This build does not carry an updater across a return. "
        f"Put {ITEMS['add']}({h!r}, {code}) after {_play(back)} at {_where(back.site)}, the "
        f"child of the scene's root Sequential that brings {h!r} back on for the last time, in place of {written} "
        f"at {_where(site)}.")


def _windows(clock: _Clock, timed: list) -> list:
    """`(key, fn, start, end, site, by an item)` for each span over which one of a handle's updaters is
    attached and not suspended, from its events (`_timed`): Manim's list as the calls and
    the items leave it."""
    attached: list = []  # [key, fn, opened at or None, site, by an item]
    out: list = []
    suspended = False
    for e, at in timed:
        def close(entry, at=at):
            if entry[2] is not None and not clock.same(entry[2], at):
                out.append((entry[0], entry[1], entry[2], at, entry[3], entry[4]))
            entry[2] = None

        if e.kind == "add":
            keys = [a[0] for a in attached]
            i = len(keys) if e.index is None else max(0, min(e.index if e.index >= 0 else len(keys) + e.index,
                                                              len(keys)))
            lo = keys[i - 1] if i > 0 else Fraction(0)
            hi = keys[i] if i < len(keys) else lo + 2
            attached.insert(i, [(lo + hi) / 2, e.fn, None if suspended else at, e.site, e.item])
        elif e.kind == "remove":
            for entry in [a for a in attached if a[1] == e.fn]:  # Manim matches by `==`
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
            out.append((entry[0], entry[1], entry[2], END, entry[3], entry[4]))
    return out


# -- suspensions: the pieces of a run around them ---------------------------------------------

def _gaps(compiler, clock: _Clock, pw: _Planned) -> list:
    """The spans `pw`'s clip is split around, as `(start, end, items)`, in order. Around a
    suspension that holds the written node (`_Planned.splits`): the node's suspension spans
    (`suspension_spans`: a tuple of items clustered together and its interval) that meet
    it. Around one that does not (the carrier frozen, another object's write, a value kept
    in Python): the write stops while the updater does, over the carrier's suspension spans
    (`suspension_spans(node, None)`, which leave out the plays declared live for it) that
    meet it. Around a live play whose clone's write is dropped (`_Planned.dropped`): the
    play's own interval. A span is tried first against the suspensions it names itself, which
    meet it unless they take no time, so a chain of holders asks the tree once for each."""
    out = []

    def meets(a, b, its) -> bool:
        return any(not (clock.le(_Pt(g, "end", giv), a) or clock.le(b, _Pt(g, "start", giv))) for g, giv in its)

    for spans, its in _suspension_reads(compiler, pw):
        named: dict = {}
        for g, giv in its:
            named.setdefault(id(g), []).append((g, giv))
        for items, iv in spans:
            a, b = _Pt(items[0], "start", iv), _Pt(_last(clock, items), "end", iv)
            if meets(a, b, [p for x in items for p in named.get(id(x), ())]) or meets(a, b, its):
                out.append((a, b, items))
    out += [(_Pt(it, "start", iv), _Pt(it, "end", iv), (it,)) for it, iv in pw.dropped]
    out.sort(key=functools.cmp_to_key(lambda x, y: -1 if clock.le(x[0], y[0]) and not clock.same(x[0], y[0])
                                      else (1 if clock.le(y[0], x[0]) and not clock.same(x[0], y[0]) else 0)))
    return out


def _suspension_reads(compiler, pw: _Planned) -> list:
    """`(spans, splits)` for each read of `suspension_spans` that `pw`'s clip is split
    around (`_gaps`): the written node's for the suspensions that hold it, the carrier's
    (`prop` None) for the rest."""
    w = pw.write
    holding = [(g, giv) for g, giv in pw.splits if any(n is w.node for n in suspended(compiler, g))]
    other = [(g, giv) for g, giv in pw.splits if not any(g is x for x, _ in holding)]
    out = []
    if holding:
        out.append((suspension_spans(compiler, w.node, w.prop), holding))
    if other:
        out.append((suspension_spans(compiler, pw.h.node, None), other))
    return out


def _unproved(compiler, spans) -> set:
    """The ids of the leaves among `spans` (`suspension_spans`) whose cluster, leaves the
    tree does not order against one another, has two or more leaves whose starts the tree
    does not prove equal: the clusters `suspension_spans` gave no span before it read the
    solve, which this build places no hold over (`_refuse_unplaced_hold`). Read from the
    clusters, never from the solved spans, so no scene builds here that the release run
    for its hold does not show."""
    from palladion.timeline.compile import _clusters
    from palladion.timeline.presence import _Event as _Edge

    if len(spans) < 2 and not any(len(items) > 1 for items, _ in spans):
        return set()
    ivs: dict = {}
    for a, iv in compiler.suspending:
        ivs.setdefault(id(a), iv)
    holds = [(x, ivs[id(x)]) for items, _ in spans for x in items if id(x) in ivs]
    out: set = set()
    for cluster in _clusters(holds, lambda x, y: not compiler._ordered(x[0], y[0])):
        if len({compiler.canonical(_Edge(1.0, iv, "start", it, 0)) for it, iv in cluster}) > 1:
            out |= {id(it) for it, _ in cluster}
    return out


def _last(clock: _Clock, items):
    """Of items held together from one instant, the one whose end the tree proves last
    (the hold runs to the latest end), else the last named."""
    return next((x for x in items if all(clock.le(_Pt(y, "end"), _Pt(x, "end")) for y in items)), items[-1])


@dataclass
class _Runs:
    """Where a write runs over one segment `[s0, s1)` (`_runs`): the pieces it runs over, in
    order (`pieces`). Where the order it needs is not proved, `unordered` names the two
    points, and `pieces` is empty."""

    pieces: list
    unordered: tuple | None = None


def _runs(s0: _Pt, s1: _Pt, gaps: list, le) -> _Runs:
    """[s0, s1) less each gap (`_gaps`), as the pieces of positive length the write runs
    over, each gap taken once, by one order: `le(a, b)`, that `a` is proved no later than
    `b` (the tree's, `_Clock.le`). Only a stateless write reaches it with gaps (a stateful
    updater under a suspender is refused by the admission, clause 5). A gap proved outside the
    segment is left out; the rest are put in
    order of their starts and swept once, a gap that starts no later than where the write is
    held to joining the hold (overlapping or adjacent) and one proved to start later closing
    it, with a piece between. Every order the sweep needs is proved, or the two points it
    cannot order are returned (`_Runs.unordered`) and no piece is, so no backwards piece
    reaches the timing solve from an order the tree does not prove (`_refuse_unordered`). Order-of-the-starts sort, then one pass: the order is asked a
    number of times that grows with the gaps' count times its logarithm."""
    def none(a, b) -> _Runs:
        return _Runs([], (a, b))

    live = [(a, b) for a, b, _ in gaps if not (le(b, s0) or le(s1, a))]
    live.sort(key=functools.cmp_to_key(lambda x, y: -1 if le(x[0], y[0]) else (1 if le(y[0], x[0]) else 0)))
    for p, q in zip(live, live[1:]):
        if not le(p[0], q[0]):
            return none(p[0], q[0])
    pieces = []
    free = s0  # where the write runs from
    for a, b in live:
        if le(a, free):  # it holds the write where it is held to, or from before s0
            if not le(b, free):
                if not le(free, b):
                    return none(free, b)
                free = b
        else:
            if not le(free, a):
                return none(free, a)
            if not le(a, s1):
                return none(a, s1)
            pieces.append((free, a))
            free = b
    if not le(s1, free):
        if not le(free, s1):
            return none(free, s1)
        pieces.append((free, s1))
    return _Runs(pieces)


def _meets(clock: _Clock, item, a: _Pt, b: _Pt, gaps: list) -> bool:
    """Whether `item` plays during the piece [a, b): not proved outside it, nor one of the
    gaps the piece's clip is split around."""
    if any(item is it or clock.within(item, it) for *_, items in gaps for it in items):
        return False
    return not (clock.le(_Pt(item, "end"), a) or clock.le(b, _Pt(item, "start")))


class Placement(NamedTuple):
    """Where a write under live plays is drawn (`classify`), each a list of `(item,
    interval)`: `through`, the plays whose copies it is drawn through; `held`, those that
    hold it frozen (none for a traced write, clause 1); `dropped`, those whose clone's write is dropped (split over the play's
    own interval); `splits`, the suspensions its clip is split around (the frozen plays over
    the run, then `held`)."""

    through: list
    held: list
    dropped: list
    splits: list


def classify(w, live: list, frozen: list, animated: dict) -> Placement:
    """The path rule (`updaters`' docstring), per live play: through the argument, the play's
    copy where the node is in its animated family (live) and a clone whose changes are
    dropped elsewhere (split around the play); every frozen play splits it. A traced write
    goes through the argument (the admission's clause 1 refuses any other path), so nothing
    is `held`. `w` gives the write's `node`; `animated` maps `id(play)` to the ids of the
    nodes it suspends."""
    through, dropped = [], []
    for it, iv in live:
        (through if id(w.node) in animated[id(it)] else dropped).append((it, iv))
    return Placement(through, [], dropped, list(frozen))


# -- one writer per property per frame --------------------------------------------------------

def check_writers(clock: _Clock, ps: list) -> list:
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
    from .updaters import UpdaterRefused, _node_name, _who

    w = p.write
    raise UpdaterRefused(
        f"{_who(p.write, p.fns)} (on {p.write.handle!r}) and {_who(q.write, q.fns)} (on {q.write.handle!r}) "
        f"both write {_node_name(w.node)}'s {w.prop} in one frame, and the emitter composes two updaters of one "
        f"property only where they run one after the other over one span. Write {w.prop} of {_node_name(w.node)} "
        "in one updater.")


# -- a run's interval on the core --------------------------------------------------------------

def _span(compiler, clock: _Clock, a: _Pt, b: _Pt, fn):
    """A run's interval on the core: a beat of free length anchored at `a` and `b`. Where
    the compile has read its solve already (step 3's, before the updaters are written), its
    solved frames are the anchors', kept as `Compiler._span` keeps a span's (`solved_frame`)."""
    from palladion.core import timing as T

    from .updaters import _site_of

    core = compiler.core
    site = _site_of(fn)
    iv = core.beat(0, min=0, max=T.Flicks(T.INT64_MAX), weight=0, label="updater", site=site)
    core.constrain(clock.anchor(a), iv.start, lo=0, hi=0, label="updater", site=site)
    core.constrain(clock.anchor(b), iv.end, lo=0, hi=0, label="updater", site=site)
    got = compiler.__dict__.get("_solved")
    if got is not None:
        frames = [_anchor_frame(compiler, clock, pt, got) for pt in (a, b)]
        if None not in frames:
            compiler.__dict__.setdefault("_span_frames", {})[id(iv)] = tuple(frames)
    return iv


def _anchor_frame(compiler, clock: _Clock, pt: _Pt, got):
    """The solved frame of `pt` in the solve `got`, None where it holds none: the edge of
    the interval whose start or end `clock.anchor` constrains to."""
    if pt.iv is not None:
        iv = pt.iv
    elif pt.item is None:
        iv = compiler.core.timeline
    else:
        iv = compiler.intervals.get(id(pt.item))
    span = None if iv is None else compiler._interval_frames(iv, got)
    return None if span is None else span[0 if pt.which == "start" else 1]
