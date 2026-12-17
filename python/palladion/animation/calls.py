"""The producer of Manim's calls under `Scene(frame_clock="manim")` (V5's emitter head 2, cut
C0b's binding bullet; M1's page, section 3.1): the release's order, executed on concrete
numbers, which `schedule.Schedule.frame_calls` and `Schedule.calls` read under that clock.

It runs the control half of the play's lifecycle as Manim CE 0.20.1 runs it
(`docs/doperpowers/plans/2026-12-12-p1-c3-play-lifecycle.md`, section 3.1, steps 0 to 5), one
play per root child (the frame-clock plan's B2), and records every updater call it makes:

0. **Construction.** The copies a class makes when its arguments are evaluated (`.animate`'s
   target, `live_copies.TABLE`'s "construction") are made of the family as it then stands.
1. **The add pass, then set-up and begin**, per top-level animation in order: the lists by
   V3's scene-list model (`scenelist.SceneList`, its add pass, set-ups and clean-ups as the
   model ports them), and each begin's copies, born with the suspended flag of what they
   copy, then the begin's suspension of its object's family. An `AnimationGroup` suspends its
   group, then begins every member; a `Succession` begins its first member.
2. **Each frame** `j` of the play, at Manim's `t_j = j·T` over `np.arange(0, R, T)`, with
   `dt = t_j − t_{j−1}` (0 at `j = 0`): each top-level animation calls its live copies
   (`update_mobjects`: a group, the members its masks left begun and not finished; a
   `Succession`, its active member), then interpolates at `t / run_time`, which moves a
   group's masks and runs a `Succession`'s hand-off loop (the active member finished, with
   its resume, and the next set up and begun, inside the frame); then the scene's pass over
   its list: each entry's updaters unless it is suspended, then its members, recursively, so
   an object the list reaches twice is called twice.
3. **After the last frame**, per top-level animation in order: its finish (a `Succession`
   finishing every member it did not reach, an `AnimationGroup` each member and then its
   group), each finish of a suspending animation resuming its object: every member resumes
   first, calling its own family at `dt` 0, and then the object calls its whole family; then
   the clean-ups (a remover's object leaves the list here).
4. **The after-loop call:** the scene's pass at `dt` 0.
5. **The body** between two plays, in the timeline's order: `AddUpdater` (with
   `call_updater=True`, one call at its instant, whether or not the object is suspended, as
   Manim's `add_updater` makes it), `RemoveUpdater`, `ClearUpdaters`, `SuspendUpdating`,
   `ResumeUpdating` (calling at its instant: by default each member resumes first and the
   object then calls its whole family at `dt` 0; with `recursive=False` it resumes and
   calls the object alone at `dt` 0, as Manim's `update(recursive=False)`), and `Add` and `Remove`
   of no length on the lists; then, before a wait that is not static
   (`Compiler.static`), the scene's pass at `dt` 0, before the wait's first frame. A static
   wait calls nothing.

**The stream** (the boundary-execution page, `docs/doperpowers/plans/2026-12-17-p1-c3-boundary-
execution.md`, section 1): every call is one event of the execution's one ordered stream
(`Event`, `_Trace.events`), beside the events that give its inputs: each leaf's begin, its
interpolate at each frame through every clock above it, its finish, each top-level animation's
clean-up after its own finish, each body item at its place, and the passes, visits, copy births
and drawn frames that place them. Whatever reads the execution reads this order: the schedule's
calls (`frame_calls`), the bake's loop, one builder call per visit, and the bake's binding ledger
and receipts (`ledger`).

A call is bound to the object (its handle), or to a copy (`schedule.CopyRef`: the animation
item that made it, the object it copies, its kind and the member's path inside it). Each
call is of one updater of one handle's `Run`: the run of that handle whose segment covers
the play or body the call falls in (`_covering`), keyed by the run's entry for that updater.

Where the scene-list model does not reach a play (`Compiler.model_reached` false at its
begin, or the model raising inside it), the lists stand as they were from there on, which is
the frame-clock plan's section 10 named difference past a stop: no entry or exit past it is
seen.

Refused by name (`UpdaterRefused`): an updater reaching what an animation copies where
`live_copies` does not bind its copies (`live_copies.UNBOUND`, a class not on the table, a
`ChangeSpeed`)."""

from __future__ import annotations

import functools
import hashlib
import struct
import types
import weakref
from dataclasses import dataclass
from dataclasses import fields as _fields
from typing import NamedTuple

from . import live_copies as LC


def root_children(compiler) -> list:
    """The scene's root children as the compile flattens the root (the frame-clock plan's
    B2; `Compiler.root_child`'s rule): the root `Sequential`'s children, with a `Sequential`
    reached only through `Sequential`s from the root flattened into its children, each as
    played; a root that is not a `Sequential` is one child."""
    return _flattened(compiler)[0]


def _flattened(compiler) -> tuple[list, dict]:
    """`(kids, spans)`: `root_children`, and for each child of the root `Sequential` (as
    played, by id) the indices `[first, last + 1)` of the root children it flattens into."""
    from palladion.timeline.animation import Sequential, played

    kids: list = []
    spans: dict = {}

    def walk(seq) -> None:
        for c in seq.items:
            c = played(c)
            if isinstance(c, Sequential):
                walk(c)
            else:
                kids.append(c)

    root = getattr(compiler, "root_item", None)
    if root is not None:
        root = played(root)
        if isinstance(root, Sequential):
            for c in root.items:
                c = played(c)
                first = len(kids)
                if isinstance(c, Sequential):
                    walk(c)
                else:
                    kids.append(c)
                spans[id(c)] = (first, len(kids))
        else:
            kids.append(root)
    return kids, spans


def finish_resumed(child) -> list:
    """The author's objects Manim resumes when a child of the root `Sequential` (as played)
    finishes or hands a member on: the family of each suspending animation's object
    (`Animation.finish`'s recursive `resume_updating`) and of each suspending group's group
    (`AnimationGroup.finish`), whether or not the author suspended them before; a `Wait`
    resumes nothing that carries updaters. Families as authored (a group Manim makes, by its
    members): a resume of an object that is not suspended does nothing, so a family the play
    edits is read wide, never short, for the objects it held at the start."""
    from palladion.timeline.animation import Parallel, Sequential, Wait, played

    SL = _Model().SL
    out: list = []

    def walk(model) -> None:
        if isinstance(model, SL.ChangeSpeed):
            walk(model.animations[0])
        elif isinstance(model, SL.AnimationGroup) and not isinstance(model, SL.TransformMatchingShapes):
            for m in model.animations:
                walk(m)
            if _suspends(model.item, None) and model.group is not None:
                out.append(model.group)
        elif _suspends(model.item, LC.TABLE.get(LC.manim_name(model.item), LC.Row(True, ()))) and \
                model.mobject is not None:
            out.append(model.mobject)

    def leaves(c) -> None:
        c = played(c)
        if isinstance(c, Sequential):
            for x in c.items:
                leaves(x)
        elif not isinstance(c, Wait):
            for x in (c.items if isinstance(c, Parallel) else [c]):
                walk(SL.animation_of(played(x)))

    leaves(child)
    family: dict = {}

    def spread(obj) -> None:
        if id(obj) in family:
            return
        if isinstance(obj, SL.Made):
            family[id(obj)] = None
            for m in obj.members:
                spread(m)
            return
        for f in obj.get_family():
            family.setdefault(id(f), f)

    for obj in out:
        spread(obj)
    return [f for f in family.values() if f is not None]


def _suspends(item, row) -> bool:
    """Whether an animation suspends its object's updating while it plays (and resumes it at
    its finish): the author's `suspend_mobject_updating` where set, else its class's (`row`,
    or a group's True)."""
    given = getattr(item, "suspend_mobject_updating", None) if item is not None else None
    if given is not None:
        return bool(given)
    return True if row is None else row.suspends


def produce_frame(schedule, frame: int) -> list:
    """Every `(run, call)` Manim makes at `frame` under its frame clock (`schedule.Call`), in
    `seq` order: the calls before the frame's picture is written, a play's end's and the body's
    at the next child's first frame, the scene's last at its frame count."""
    return list(_trace(schedule).frames.get(frame, ()))


def run_frames(schedule, run) -> tuple[int, int]:
    """`run`'s first and last frame under Manim's frame clock: the first frame of the first
    root child of positive length its segment covers, and the frame its segment ends on (the
    next child's first frame, or the scene's frame count), where its end's calls fall."""
    t = _trace(schedule)
    a, b = t.covers(run)
    return t.boundary_frame(a), t.boundary_frame(b)


# -- V3's scene-list model, read here alone --------------------------------------------------------

class _Model:
    """Every read of V3's scene-list model (`listpresence`, `scenelist`), in one place: its
    public seam (`initial_lists`, `SceneList.start_run`, `SceneList.apply_event`, `Event`,
    `is_scene_add`, `is_scene_remove`) and its public names (`Play`, `Wait`, `SceneAdd`,
    `SceneRemove`, `animation_of`, the model's animation classes and its two raises)."""

    def __init__(self):
        from palladion.timeline import listpresence as LP, scenelist as SL

        self.LP, self.SL = LP, SL

    def lists(self, scene):
        """The lists before the timeline, started as the compile's run of the model starts them
        (guarded, no marks). The producer plays one `Play` per root child, in sequence, so no
        play of its own has a `Par` above it: the run's timeline is given as none."""
        sl = self.LP.initial_lists(scene)
        sl.start_run(None, guard=True)
        return sl

    def apply(self, kind: str, play, data, sl, index: int, fps: float, edits: bool = False):
        """One event of a play on the lists (`SceneList.apply_event`): "begin" (the add pass,
        the set-ups and begins), "frame" (a `Succession`'s hand-off, `data` its `(frame,
        order, succession, k)`) or "end" (the finishes and clean-ups). `index` is the event's
        position in the run the lists started (`lists`), which the model records as the event of
        each write; the run's plans are the lists' own. With `edits`, the event's edits of the
        scene's list, each by the animation whose step made it (`apply_event`'s), else None."""
        return sl.apply_event(self.SL.Event(kind, play, play, data, index), fps, edits)

    def between(self, item) -> bool:
        """An `Add` of no length between plays: Manim's `Scene.add`."""
        return self.SL.is_scene_add(item)

    def scene_remove(self, item) -> bool:
        """V5's `Remove` between plays: Manim's `Scene.remove`."""
        return self.SL.is_scene_remove(item, True)


# -- the trace: one per schedule ----------------------------------------------------------------

_TRACES: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_DOUBLE = struct.Struct("<d")  # a float's bits in the digest (`_Trace.digest`, `_state`)


def _trace(schedule) -> _Trace:
    got = _TRACES.get(schedule)
    if got is None:
        got = _TRACES[schedule] = _Trace(schedule)
    return got


@dataclass(frozen=True)
class Record:
    """One call as the producer executed it, before it is keyed to a run: `frame`, the frame
    it falls before; `at`, the index of the root child whose run covers it; `phase` and `side`
    (`schedule.PHASES`); `handle` and `fn`, whose updater it is; `bound`, the handle or a
    `CopyRef`; `dt`, Manim's double (None for an updater without `dt`); `item`, the release's
    item number (i during the i-th play or wait, i − 0.5 in the body before it) and `role`
    (`original`, or the copy's class and attribute, `" member"` inside it), as the updater-calls
    golden writes them; `maker`, the root child index of the body item that makes the call (an
    `AddUpdater` with `call_updater`, a `ResumeUpdating`), None for a call no body item makes;
    `occ`, which attachment of `fn` on the object it is, counting the same function objects before it
    in Manim's list (a function attached twice is called twice, once as each; two equal bound
    methods, each made by its own attribute lookup, are two attachments, never one counted twice); `event`, for a call
    the script makes before the first play, its event's place in the script (`_Event.n`, the
    `n` of `updaters.made_at_the_line` and `Pending`), None for every other call; `serial`, the
    call's event in the stream (`Event.serial`); `visit`, the serial of its visit (`VISIT`: the one
    `Mobject.update` of one object or copy that makes it, with the visit's other calls), or, for a
    call the script or a body item makes directly (`add_updater(..., call_updater=True)`: no
    `Mobject.update`), its own serial: a visit of that one call."""

    frame: int
    at: int
    phase: str
    side: str | None
    handle: object
    fn: object
    bound: object
    dt: float | None
    item: float
    role: str
    maker: int | None = None
    occ: int = 0
    event: int | None = None
    serial: int = -1
    visit: int = -1


# -- the stream: every event of the execution, in its order (the boundary-execution page, section 1) --------
#
# The calls are events of one stream with the lifecycle events that produce their inputs, so
# whatever reads the execution (the schedule's calls, the bake's loop, its binding ledger and its
# receipts, `ledger`) reads one order. The value events (`BEGIN`, `INTERPOLATE`, `FINISH`,
# `CLEANUP`, `BODY`, `LINE`) carry what the release does to a value; the structural ones (`SETUP`,
# `COPY`, `SUSPEND`, `RESUME`, `ADD_PASS`, `LISTS_END`, `PASS`, `VISIT`, `DRAW`) where it stands; `END`
# seals it, so a stream cut at its tail is told from a whole one (`ledger.Receipts.check`).

LINE = "line"  # a script call before the timeline: add_updater, remove_updater, clear_updaters, suspend, resume
BODY = "body"  # a root child of no length, at its place among the body's items
ADD_PASS = "add_pass"  # a play's (or wait's) add pass and set-ups on the lists (the model's "begin")
CONSTRUCT = "construct"  # a leaf's construction: the copies its arguments make (`.animate`'s target)
SETUP = "setup"  # a top-level animation's, or a Succession member's at its hand-off, `_setup_scene`
COPY = "copy"  # a copy of an object's family born (`subject`: its `CopyRef`)
# (recorded for classes with a `live_copies` row; other classes' copies are P2's, by CE rows)
BEGIN = "begin"  # a leaf's begin: its starting copies made, its object suspended, its interpolate(0)
SUSPEND = "suspend"  # a begin's suspension of its object's family (a leaf's object, a group's group)
INTERPOLATE = "interpolate"  # a leaf's interpolate at `alpha` (its own, after every clock above it; a fade-out's
# at 0 inside its clean-up, `j` None)
FINISH = "finish"  # a leaf's finish: its interpolate(1)
RESUME = "resume"  # a finish's, or a body item's, resume of a family (its zero-time calls follow)
CLEANUP = "cleanup"  # a top-level animation's `clean_up_from_scene`, after its finish
LISTS_END = "lists_end"  # a play's clean-ups applied to the lists (the model's "end", after the last)
PASS = "pass"  # the scene's update pass (`phase`: frame, after_loop, wait_entry)
VISIT = "visit"  # one `Mobject.update` of one object or copy that makes calls (its calls follow)
CALL = "call"  # one updater call (`record`)
DRAW = "draw"  # a frame's picture taken (`count` frames: a frozen wait's block is one)
END = "end"  # the stream's last event, once: what follows the execution's last event is nothing
KINDS = (LINE, BODY, ADD_PASS, CONSTRUCT, SETUP, COPY, BEGIN, SUSPEND, INTERPOLATE, FINISH, RESUME, CLEANUP,
         LISTS_END, PASS, VISIT, CALL, DRAW, END)
VALUE_KINDS = frozenset((LINE, BODY, BEGIN, INTERPOLATE, FINISH, CLEANUP))


class Event(NamedTuple):
    """One event of the execution (`KINDS`), in order: `serial`, its index in the stream;
    `frame`, the frame it falls before (as `Record.frame`); `at`, the index of the root child
    whose run covers it; `item`, the release's item number (`Record.item`); `phase` and `side`,
    a call's or a pass's place (`schedule.PHASES`); `anim`, the SDK item (as played) a lifecycle
    event belongs to, and `path`, its place: the top-level animation's index in its play, then
    the member indices down to it; `subject`, the object (a handle, or the `CopyRef` of a copy)
    it acts on; `j`, the frame's index in its play; `alpha`, the progress handed to a leaf's
    interpolate (the release's double, before the leaf's own rate function); `dt`, a call's or a
    pass's `dt`; `record`, a call's `Record`; `visit`, a call's visit (`Record.visit`); `count`,
    the frames a `DRAW` covers; `maker`, a body item's or line call's root child index; `source`,
    for a `COPY`, what Manim copies: the object, or the copy's `CopyRef` (a target's copy is the
    target's, the author's for a given target). A tuple, so it is made at a tuple's cost and never
    changes; two events of one stream are never equal (their serials differ)."""

    serial: int
    kind: str
    frame: int
    at: int
    item: float
    phase: str | None = None
    side: str | None = None
    anim: object = None
    path: tuple = ()
    subject: object = None
    j: int | None = None
    alpha: float | None = None
    dt: float | None = None
    record: Record | None = None
    visit: int | None = None
    count: int = 1
    maker: int | None = None
    source: object = None


class _Trace:
    def __init__(self, schedule):
        from .schedule import Call

        compiler = schedule.compiler  # never kept: `_TRACES` holds the trace by its schedule, weakly
        self.kids, self.spans = _flattened(compiler)
        loop = _Loop(compiler, schedule, self.kids)
        loop.run()
        self.records: list = loop.records
        self.events: list = loop.stream  # the whole stream, the records' calls among its events
        self.child_frames = loop.child_frames  # index -> first frame (positive children), and the end
        self.places = loop.places  # id(item) -> (its play's item number, its path, its leaves' items, the item)
        self._labels = _labels(compiler, loop)  # id(object) -> its name across fresh runs of the script (`digest`)
        # id(updater) -> its instance's state as its first trace read it (`_instance_once`), before any call ran
        self._instances: dict = {}
        for rec in loop.records:
            if id(rec.fn) not in self._instances:
                self._instances[id(rec.fn)] = _instance_once(rec.fn)
        self.total = loop.frame
        self.frames: dict = {}
        by_handle: dict = {}
        for r in schedule.runs():
            by_handle.setdefault(id(r.handle), []).append(r)
        self._ranges = {id(r): self._range(r) for r in schedule.runs()}
        self.uncovered: list = []  # records no run's entry keys: calls Manim makes that no run holds
        for rec in self.records:
            run = self._covering(by_handle.get(id(rec.handle), ()), rec)
            keys = [] if run is None else [k for k, f, _ in run.entries if f is rec.fn]  # its own attachment
            if rec.occ >= len(keys):
                self.uncovered.append(rec)
                continue
            out = self.frames.setdefault(rec.frame, [])
            out.append((run, Call(rec.dt, rec.bound, rec.phase, rec.side, keys[rec.occ], len(out), rec.maker,
                                   rec.event, rec.fn, rec.serial, rec.visit)))
        self.edits = loop.edits  # under the ledger's capture, each play's edits of the scene's list (`_Loop.edits`)

    def _range(self, run) -> tuple[int, int]:
        def index(pt) -> int:
            if pt.item is None:
                return 0 if pt.which == "start" else len(self.kids)
            from palladion.timeline.animation import played

            first, end = self.spans.get(id(played(pt.item)), (None, None))
            if first is None:
                raise AssertionError(f"internal: a run's point {pt!r} is not on a child of the root Sequential")
            return first if pt.which == "start" else end

        return index(run.start), index(run.end)

    def covers(self, run) -> tuple[int, int]:
        return self._ranges[id(run)]

    def digest(self) -> str:
        """The stream as the bytes of its events' places (`Event`), objects by names that survive a
        fresh run of the script (`_labels`: a node by its place in the trees the compile writes, an
        animation by its place in its play, an item by its place among the compile's), else by
        their first appearance in it, and each call's updater by its definition (`_callback`) and
        its instance's state (`_instance_once`: as the object's first trace read it, before any call ran):
        two compiles of one scene that execute the same events on the same objects give the same
        digest, and one whose updater moved to another object, or whose two lambdas, or two
        instances of one factory, swapped, does not. The bake's samples carry it, so the compile
        that plays them can check that it executes what the recording executed (`bake._begin`).

        Each event is one line, `|` between its fields in `Event`'s order, then its call's (the
        updater's `_callback` and `_instance`, the record's `occ` and `role`, its handle); the
        objects are named in the order the line was always made: the call's handle, then the
        event's `anim`, `subject` and `source` (a first appearance numbers what has no label). A
        name and a callback's text are each made once per object (`refs`, `named`); the stream is
        hashed whole, the bytes the lines would hash one by one."""
        from .schedule import CopyRef

        labels, seen, refs, named = self._labels, {}, {}, {}
        pack = _DOUBLE.pack

        def ref(x) -> str:
            if x is None:
                return "-"
            got = refs.get(id(x))
            if got is None:
                if isinstance(x, CopyRef):
                    got = f"copy({ref(x.play)},{ref(x.member)},{x.kind},{x.path})"
                else:
                    got = labels.get(id(x))
                    if got is None:
                        got = f"#{seen.setdefault(id(x), len(seen))}"
                refs[id(x)] = got  # every object named is the stream's, alive while it runs: an id names one
            return got

        lines = []
        for (serial, kind, frame, at, item, phase, side, anim, path, subject, j, alpha, dt, record, visit, count,
             maker, source) in self.events:
            if record is None:
                call = ""
            else:
                fn = record.fn
                head = named.get(id(fn))
                if head is None:
                    head = named[id(fn)] = f"{_callback(fn)}/{self._instances[id(fn)]}/"
                call = f"{head}{record.occ}/{record.role}/{ref(record.handle)}"
            lines.append(f"{serial}|{kind}|{frame}|{at}|{'-' if item is None else pack(float(item)).hex()}|{phase}|"
                         f"{side}|{ref(anim)}|{path}|{ref(subject)}|{j}|"
                         f"{'-' if alpha is None else pack(float(alpha)).hex()}|"
                         f"{'-' if dt is None else pack(float(dt)).hex()}|{visit}|{count}|{maker}|{ref(source)}|{call}\n")
        return hashlib.sha256("".join(lines).encode()).hexdigest()

    def fingerprint(self, schedule) -> list:
        """The trace as lines of text, for two compiles of one scene to compare (`bake._same_stream`):
        its digest; every event, every field of it and of its call's record, objects named by their
        labels (`_labels`), else by their first appearance, floats by their bits; the records no run
        covers (`uncovered`, by serial); and each frame's calls, each by its run's place among
        `schedule`'s runs, its key and its place in the frame. What the compile reads of the trace
        (the refusals, the frames, the digest) is a function of these."""
        from .schedule import CopyRef

        labels, seen = self._labels, {}

        def ref(x) -> str:
            if x is None:
                return "-"
            if isinstance(x, CopyRef):
                return f"copy({ref(x.play)},{ref(x.member)},{x.kind},{x.path})"
            got = labels.get(id(x))
            return got if got is not None else f"#{seen.setdefault(id(x), len(seen))}"

        def text(v) -> str:
            if v is None:
                return "-"
            if isinstance(v, float):
                return _DOUBLE.pack(v).hex()
            if isinstance(v, (bool, int, str, tuple)):
                return repr(v)
            return ref(v)

        lines = [f"digest|{self.digest()}"]
        for e in self.events:
            r = e.record
            lines.append("|".join(text(v) for v in e[:13]) + "|" + "|".join(text(v) for v in e[14:]) + "|" + (
                "" if r is None else "/".join(text(getattr(r, f.name)) for f in _fields(r))))
        lines.append("uncovered|" + ",".join(str(r.serial) for r in self.uncovered))
        place = {id(run): i for i, run in enumerate(schedule.runs())}
        for f in sorted(self.frames):
            lines.append(f"frame {f}|" + ";".join(f"{place[id(run)]}/{c.key!r}/{c.seq}" for run, c in self.frames[f]))
        return lines

    def _covering(self, runs, rec):
        for r in runs:
            a, b = self._ranges[id(r)]
            if a <= rec.at < b and any(f is rec.fn for _, f, _ in r.entries):
                return r
        return None

    def boundary_frame(self, index: int) -> int:
        """The first frame of the first root child of positive length at or after `index`, or
        the scene's frame count."""
        for i in range(index, len(self.kids)):
            if i in self.child_frames:
                return self.child_frames[i]
        return self.total


def _callback(fn) -> str:
    """A callback's name across fresh runs of the script (`_Trace.digest`): its definition, the
    code object's file (relative to the repository holding it), first line, column and a hash of
    its code, so two lambdas that share a qualified name are two names; a bound method by its
    function's (its receiver is the call's own, named apart), a partial by its function's, a
    callable object by its class's `__call__`; a callable with no code by its type's name."""
    f = getattr(fn, "__func__", fn)
    while isinstance(f, functools.partial):
        f = f.func
    code = getattr(f, "__code__", None)
    if code is None:
        code = getattr(getattr(type(f), "__call__", None), "__code__", None)
    if code is None:
        return type(f).__qualname__
    return _definition(code)


# id(updater) -> (a weak reference to it, its `_instance` as the first trace that met it read it), while it lives
_INSTANCES: dict = {}


def _instance_once(fn) -> str:
    """`fn`'s instance state (`_instance`) as the first trace that met this object read it, before
    any of its calls ran: the compile that plays a recording names each updater as the recording
    did, though the recording's steps changed what its closure holds (a counter it keeps), and
    another object (a swap) is named by its own. An object no weak reference reaches is read at
    every trace."""
    got = _INSTANCES.get(id(fn))
    if got is not None and got[0]() is fn:
        return got[1]
    state = _instance(fn)
    try:
        ref = weakref.ref(fn, lambda _, key=id(fn): _INSTANCES.pop(key, None))
    except TypeError:
        return state
    _INSTANCES[id(fn)] = (ref, state)
    return state


def _instance(fn) -> str:
    """What tells two instances of one definition apart (`_callback` names the definition): the
    values a function's closure cells, defaults and keyword defaults hold, and a partial's
    arguments and keywords, each layer from the outside in (a bound method's function's: its
    receiver is the call's own, named apart). A bool, int, float (its bits), str, bytes or None,
    or a tuple of those, by value; anything else by its type's qualified name alone, never by
    its identity or its repr, so fresh runs of one script give the same text."""
    parts = []
    f = getattr(fn, "__func__", fn)
    while isinstance(f, functools.partial):
        parts.append(f"p({','.join(map(_state, f.args))};"
                     f"{','.join(k + '=' + _state(v) for k, v in sorted(f.keywords.items()))})")
        f = f.func
    f = getattr(f, "__func__", f)
    cells = []
    for c in getattr(f, "__closure__", None) or ():
        try:
            cells.append(_state(c.cell_contents))
        except ValueError:  # a cell not yet bound
            cells.append("<empty>")
    defaults = getattr(f, "__defaults__", None) or ()
    kw = getattr(f, "__kwdefaults__", None) or {}
    parts.append(f"c({','.join(cells)});d({','.join(map(_state, defaults))});"
                 f"k({','.join(k + '=' + _state(v) for k, v in sorted(kw.items()))})")
    return "|".join(parts)


def _state(v) -> str:
    """One value of an instance's state (`_instance`)."""
    if v is None:
        return "None"
    if isinstance(v, bool):
        return "T" if v else "F"
    if isinstance(v, int):
        return f"i{int(v)}"
    if isinstance(v, float):
        return "f" + _DOUBLE.pack(float(v)).hex()
    if isinstance(v, str):
        return "s" + str(v).encode("utf-8", "surrogatepass").hex()
    if isinstance(v, bytes):
        return "b" + bytes(v).hex()
    if isinstance(v, tuple):
        return "(" + ",".join(map(_state, v)) + ")"
    return "<" + type(v).__qualname__ + ">"


@functools.cache
def _definition(code) -> str:
    cols = [c for line, _, c, _ in code.co_positions() if line == code.co_firstlineno and c is not None]
    h = hashlib.sha256()

    def feed(c):
        h.update(c.co_code)
        h.update(repr((c.co_names, c.co_varnames)).encode())
        for k in c.co_consts:
            if isinstance(k, types.CodeType):
                feed(k)
            elif isinstance(k, frozenset):  # its repr's order follows string hashing, which differs per process
                h.update(repr(sorted(map(repr, k))).encode())
            else:
                h.update(repr(k).encode())

    feed(code)
    return f"{_in_repository(code.co_filename)}:{code.co_firstlineno}:{min(cols, default=-1)}:{h.hexdigest()[:16]}"


@functools.cache
def _in_repository(filename: str) -> str:
    """`filename` relative to the nearest directory above it that holds a `.git`, else its name."""
    from pathlib import Path

    p = Path(filename)
    for parent in p.parents:
        if (parent / ".git").exists():
            return p.relative_to(parent).as_posix()
    return p.name


def _labels(compiler, loop) -> dict:
    """`id(object) -> name` for what the stream refers to, deterministic across fresh runs of one
    script (`_Trace.digest`): a handle (or any object with a node) by its node's index in the trees
    the compile writes (`bake._node_index`); an animation a play built by its play and path
    (`_Loop.places`); any other timeline item by its index among the compile's items."""
    from .bake import _node_index

    handles = list(loop.handles.values())
    index, order = _node_index(compiler, handles)
    out: dict = {}
    for i, item in enumerate(list(compiler.items) + list(compiler.__dict__.get("_wrappers", ()))):
        out.setdefault(id(item), f"item{i}")
    for play, path, _, item in loop.places.values():
        out[id(item)] = f"anim({play!r},{path})"
    for n in order:
        out[id(n)] = f"node{index[id(n)]}"
    for h in handles:
        n = getattr(h, "node", None)
        if n is not None and id(n) in index:
            out[id(h)] = f"node{index[id(n)]}"
    for h in list(loop.keep.values()):  # every object the run touched (members, suspenders)
        n = getattr(h, "node", None)
        if n is not None and id(n) in index:
            out.setdefault(id(h), f"node{index[id(n)]}")
    return out


# -- the release's loop, executed ------------------------------------------------------------

def _occ(fns: list, fn, index) -> int:
    """Which attachment of `fn` the one just inserted into `fns` at `index` (None: appended) is:
    the same function objects before it."""
    n = len(fns)
    at = n - 1 if index is None else max(0, min(index if index >= 0 else n - 1 + index, n - 1))
    return sum(1 for g in fns[:at] if g is fn)


class _Copy:
    """A copy a play made of an object's family (Manim's `Mobject.copy`): its updaters and
    suspended flag as they stood when it was made, and its members' copies."""

    __slots__ = ("source", "fns", "suspended", "kids", "bound", "role", "birth")

    def __init__(self, source, fns, suspended, kids, bound, role, birth=-1):
        self.source, self.fns, self.suspended, self.kids = source, fns, suspended, kids
        self.bound, self.role, self.birth = bound, role, birth


class _Leaf:
    """A top-level or member animation that is not a group: its SDK item, the model's
    animation (`scenelist`), its row of the table and its copies once made."""

    def __init__(self, model, item, row, suspends, subject, member=None, strip=0):
        self.model, self.item, self.row, self.suspends, self.subject = model, item, row, suspends, subject
        self.copies: dict = {}  # attribute -> _Copy (or None: a copy that carries no updater)
        self.run_time = float(model.run_time)
        # what a call on a copy is bound to (`CopyRef.member`), and the path's prefix to drop: a
        # copy of `FadeTransform`'s group is bound to the object whose family is its first member
        self.member, self.strip = subject if member is None else member, strip
        self.path: tuple = ()  # its place in its play (`Event.path`), set once the play's tree is built


class _Group:
    """An `AnimationGroup` or a `Succession` (`succession`): its members, timings and clock
    as the model holds them (`scenelist.AnimationGroup`, Manim's arithmetic), and its state."""

    def __init__(self, model, item, members, succession, suspends):
        self.model, self.item, self.members, self.succession, self.suspends = model, item, members, succession, \
            suspends
        self.run_time = float(model.run_time)
        n = len(members)
        self.begun, self.finished, self.time = [False] * n, [False] * n, 0.0
        self.active = None  # a Succession's active index (None once every member is done)
        self.path: tuple = ()  # its place in its play (`Event.path`)


class _Loop:
    def __init__(self, compiler, schedule, kids):
        self.model = _Model()
        self.c, self.schedule, self.kids = compiler, schedule, kids
        self.T = 1.0 / float(compiler.s.frame_rate)  # Manim's 1 / fps over its float frame rate
        self.records: list = []
        # id(updater) -> (the updater, whether Manim hands it dt: `_takes_dt`), its signature read once a trace;
        # the updater kept, so its id names it while the trace runs
        self.takes_dt: dict = {}
        self.stream: list = []  # the stream (`Event`), every record's call among its events
        self.visit = -1  # the serial of the running visit (`VISIT`), or -1 outside one
        self.j = None  # the running frame's index in its play
        self.child_frames: dict = {}
        self.places: dict = {}  # id(item) -> (play, path, leaf items under it, item): each animation a play built
        self.frame = 0
        self.at = 0
        self.item = -0.5
        self.maker = None  # the root child index of the body item being run (`body`)
        self.line_event = None  # the script's event being applied before the first play (`start`)
        self.phase, self.side = None, None
        self.ups: dict = {}  # id(object) -> its updaters in Manim's list order
        self.susp: dict = {}  # id(object) -> Manim's `updating_suspended`
        self.keep: dict = {}
        self.handles = {id(r.handle): r.handle for r in schedule.runs()}
        from .updaters import _events

        for h in compiler.__dict__.get("_reached") or ():  # and every handle with updater events, run or none:
            if _events(h):  # a call at a body item (`ResumeUpdating`) of one with none is still Manim's
                self.handles.setdefault(id(h), h)
        self.sl = self.model.lists(compiler.s)
        self.lists_stopped = False
        self.ever_on: set = set(self.sl.get_mobject_family_members())  # every object listed so far, by id
        self.events = 0  # the lists' events applied so far in this run: the next event's index
        from . import ledger

        # under the ledger's capture (`ledger.self_check`): (id(the play's item), "begin" or "end") -> the
        # event's edits of the scene's list, each by the animation whose step made it (`_Model.apply`)
        self.edits: dict | None = {} if ledger.self_check() else None

    # -- updaters and suspension, on objects and copies ----------------------------------
    def start(self) -> None:
        """Before the first play: every handle's calls, in the script's order across handles
        (`_Event.n`), each applied as Manim's method applies it, with the calls Manim makes there
        (`add_updater(..., call_updater=True)`, `resume_updating()`) at frame 0, before the body.
        The traced emitter applies those two as base edits at the line instead
        (`updaters._call_now`), and skips them here (`updaters._made_at_the_line`)."""
        from .updaters import _events

        evs = sorted(((e.n, k, h, e) for h in self.handles.values() for k, e in enumerate(_events(h))),
                     key=lambda x: (x[0], x[1]))
        for h in self.handles.values():
            self.ups[id(h)], self.keep[id(h)] = [], h
        self.phase, self.side = None, "before"
        resumed: set = set()
        for n, _, h, e in evs:
            fns = self.ups[id(h)]
            self.line_event = n
            if e.kind != "resume" or n not in resumed:  # a recursive resume is one script call, made once
                self.event(LINE, subject=h, phase=e.kind)
            if e.kind == "add":
                fns.append(e.fn) if e.index is None else fns.insert(e.index, e.fn)
                if e.call:
                    self.phase = "call_updater"
                    self.call(h, e.fn, h, 0.0, "original", _occ(self.ups[id(h)], e.fn, e.index))
            elif e.kind == "remove":
                self.ups[id(h)] = [f for f in fns if not f == e.fn]
            elif e.kind == "clear":
                self.ups[id(h)] = []
            elif e.kind == "suspend":
                self.susp[id(h)] = True
            elif e.kind == "resume" and n not in resumed:  # one call of Manim's recursive method
                resumed.add(n)
                self.phase = "body_resume"
                top = e.top if e.top is not None else h
                self.keep[id(top)] = top
                if e.recursive:
                    self.resume(top)
                else:  # `resume_updating(recursive=False)`: `update(dt=0, recursive=False)`
                    self.susp.pop(id(top), None)
                    self.update(top, 0.0, recursive=False)
        self.phase, self.side, self.line_event = None, None, None

    def event(self, kind: str, **fields) -> Event:
        """Appends one event to the stream at the loop's place (its frame, root child and item)."""
        ev = Event(len(self.stream), kind, self.frame, self.at, self.item, **fields)
        self.stream.append(ev)
        return ev

    def animation(self, kind: str, a, **fields) -> Event:
        """A lifecycle event of `a` (a `_Leaf` or `_Group`), at its place in its play."""
        return self.event(kind, anim=a.item, path=a.path, **fields)

    def members(self, obj) -> tuple:
        return tuple(self.sl.submobjects(obj))

    def call(self, handle, fn, bound, dt: float, role: str, occ: int = 0) -> None:
        from .updaters import _takes_dt

        serial = len(self.stream)
        visit = self.visit if self.visit >= 0 else serial  # a direct invocation is a visit of its own
        takes = self.takes_dt.get(id(fn))
        if takes is None:
            takes = self.takes_dt[id(fn)] = (fn, _takes_dt(fn))
        rec = Record(self.frame, self.at, self.phase, self.side, handle, fn, bound,
                     float(dt) if takes[1] else None, self.item, role, self.maker, occ, self.line_event,
                     serial, visit)
        self.records.append(rec)
        self.event(CALL, phase=self.phase, side=self.side, subject=bound, j=self.j, dt=rec.dt, record=rec,
                   visit=visit, maker=self.maker)

    def visiting(self, subject, fns: list, dt: float) -> int:
        """Opens a visit of `subject` (the one `Mobject.update` of it that calls `fns`): its `VISIT`
        event, whose serial the visit's calls carry; the visit before it, to restore."""
        was = self.visit
        self.visit = self.event(VISIT, phase=self.phase, side=self.side, subject=subject, j=self.j, dt=float(dt),
                                maker=self.maker).serial
        return was

    def update(self, obj, dt: float, recursive: bool = True) -> None:
        """Manim's `Mobject.update(dt, recursive)` on an object: its updaters in list order
        unless it is suspended, then, when recursive, its members', each by its own suspension
        (`mobject.py:932-941`: a member resumed alone is called through its suspended holder)."""
        if not self.susp.get(id(obj)):
            fns = list(self.ups.get(id(obj), ()))
            if fns:
                was = self.visiting(obj, fns, dt)
                for i, fn in enumerate(fns):
                    self.call(obj, fn, obj, dt, "original", sum(1 for g in fns[:i] if g is fn))
                self.visit = was
        if recursive:
            for m in self.members(obj):
                self.update(m, dt)

    def update_copy(self, cp: _Copy, dt: float) -> None:
        """`update` on a play's copy of an object and its members' copies."""
        if not cp.suspended and cp.fns:
            was = self.visiting(cp.bound, cp.fns, dt)
            for i, fn in enumerate(cp.fns):
                self.call(cp.source, fn, cp.bound, dt, cp.role, sum(1 for g in cp.fns[:i] if g is fn))
            self.visit = was
        for k in cp.kids:
            self.update_copy(k, dt)

    def suspend(self, obj) -> None:
        """Manim's recursive `suspend_updating`."""
        self.susp[id(obj)] = True
        self.keep[id(obj)] = obj
        for m in self.members(obj):
            self.suspend(m)

    def resume(self, obj) -> None:
        """Manim's recursive `resume_updating`: each member resumes (and updates its own
        family) first, then the object updates its whole family at `dt` 0."""
        self.susp.pop(id(obj), None)
        for m in self.members(obj):
            self.resume(m)
        self.update(obj, 0.0)

    def carries(self, obj) -> bool:
        """Whether an updater is attached anywhere in `obj`'s family now."""
        return any(self.ups.get(i) for i in self.sl.family(obj))

    def born(self, leaf: _Leaf, kind: str, attribute: str, source) -> None:
        """The birth of a copy of `leaf`'s whose family no updater rides: its `COPY` event, as Manim
        makes it from `source` (the object, or the copy's `CopyRef`), with no receiver to call."""
        from .schedule import CopyRef

        self.animation(COPY, leaf, subject=CopyRef(leaf.item, leaf.member, kind, None), phase=attribute,
                       source=source)

    def copy(self, leaf: _Leaf, obj, kind: str, attribute: str, path=()):
        """A play's copy of `obj` (its family copied whole) and its members' that an updater rides,
        each born where it is made (`COPY`); None where no updater rides the family, whose birth
        (the whole family's, `born`) is still an event."""
        from .schedule import CopyRef

        if not self.carries(obj):
            if not path:
                self.born(leaf, kind, attribute, obj)
            return None
        name = LC.manim_name(leaf.item)
        own = path[leaf.strip:]
        role = f"{name}.{attribute}" + (" member" if own else "")
        kids = [k for k in (self.copy(leaf, m, kind, attribute, path + (i,)) for i, m in enumerate(self.members(obj)))
                if k is not None]
        bound = CopyRef(leaf.item, leaf.member, kind, own or None)
        birth = self.animation(COPY, leaf, subject=bound, phase=attribute, source=obj).serial
        return _Copy(obj, list(self.ups.get(id(obj), ())), bool(self.susp.get(id(obj))), kids, bound, role, birth)

    def recopy(self, leaf: _Leaf, cp: _Copy | None, kind: str, attribute: str, path=(), source=None):
        """A copy of a copy (Manim's `target_copy`, `target_mobject.copy()`, `source` the copied
        one's `CopyRef`): the same updaters and suspended flags, bound as the new copy; None, born
        all the same (`born`), where no updater rides the copied one."""
        from .schedule import CopyRef

        if cp is None:
            if not path:
                self.born(leaf, kind, attribute, source)
            return None
        role = f"{LC.manim_name(leaf.item)}.{attribute}" + (" member" if path else "")
        kids = [self.recopy(leaf, k, kind, attribute, path + k.bound.path[len(path):len(path) + 1])
                for k in cp.kids]
        bound = CopyRef(leaf.item, leaf.member, kind, path or None)
        birth = self.animation(COPY, leaf, subject=bound, phase=attribute, source=cp.bound).serial
        return _Copy(cp.source, list(cp.fns), cp.suspended, kids, bound, role, birth)

    # -- the scene's pass ------------------------------------------------------------------
    def scene_pass(self, dt: float) -> None:
        self.event(PASS, phase=self.phase, side=self.side, j=self.j, dt=float(dt))
        for m in list(self.sl.mobjects):
            self.update(m, dt)

    @staticmethod
    def place(a, path: tuple) -> None:
        """Sets each node of a built play's tree to its place (`Event.path`)."""
        a.path = path
        if isinstance(a, _Group):
            for i, m in enumerate(a.members):
                _Loop.place(m, path + (i,))

    def register(self, a) -> tuple:
        """Each node of a built play's tree in `places`, with the leaf items beneath it."""
        leaves = tuple(x for m in a.members for x in self.register(m)) if isinstance(a, _Group) else (a.item,)
        if a.item is not None:
            self.places.setdefault(id(a.item), (self.item, a.path, leaves, a.item))
        return leaves

    # -- animations ------------------------------------------------------------------------
    def build(self, model):
        """The executed form of a model animation: a `_Group` for a group, a `_Leaf` otherwise,
        refused where an updater reaches what it copies and the table does not bind it."""
        SL = self.model.SL
        item = model.item
        if isinstance(model, SL.ChangeSpeed):
            self._unbound(model, "ChangeSpeed", "rescales the time it hands what it holds",
                          [model.mobject, self._target(model)])
            return self.build(model.animations[0])
        if isinstance(model, SL.AnimationGroup) and not isinstance(model, SL.TransformMatchingShapes):
            members = [self.build(m) for m in model.animations]
            return _Group(model, item, members, isinstance(model, SL.Succession), _suspends(item, None))
        name = LC.manim_name(item) if item is not None else "Wait"
        row = LC.TABLE.get(name)
        subject = model.mobject
        if row is None:
            what = LC.UNBOUND.get(name, "copies of its object this build has no record of")
            self._unbound(model, name, f"makes {what}", [model.mobject, self._target(model)])
            row = LC.Row(True, ())
        elif row.group or any(made == "given" for _, _, made in row.copies):
            self._unbound(model, name, "runs its target's own updaters, or a copy of them, each frame",
                          [self._target(model)])
        suspends = _suspends(item, row)
        if row.group:
            from palladion.timeline.animation import played

            return _Leaf(model, item, row, suspends, subject, member=played(item).mobject, strip=1)
        return _Leaf(model, item, row, suspends, subject)

    @staticmethod
    def _target(model):
        from palladion.timeline.animation import played

        return getattr(played(model.item), "target_mobject", None) if model.item is not None else None

    def _unbound(self, model, name: str, what: str, objs=None) -> None:
        """Refused where an updater is attached in the family of one of `objs` (what `model`
        animates, by default)."""
        from .updaters import UpdaterRefused, _play, _where, clock_only, exact_remedy

        for obj in [model.mobject] if objs is None else objs:
            if obj is None or not self.carries(obj):
                continue
            item = model.item
            raise clock_only(UpdaterRefused(
                f"{_play(item)} at {_where(item.site)} {what}, and an updater is attached to {obj!r} or one of its "
                f"members: under Manim's frame clock (frame_clock='manim') this build places Manim's calls only on "
                f"the copies it has a record of for {name}. {exact_remedy(self.c)}"))

    def construct(self, a) -> None:
        if isinstance(a, _Group):
            for m in a.members:
                self.construct(m)
            return
        if any(made == "construction" for _, _, made in a.row.copies):
            self.animation(CONSTRUCT, a, subject=a.subject)
        for attribute, kind, made in a.row.copies:
            if made == "construction":
                a.copies[attribute] = self.copy(a, a.subject, kind, attribute)

    def begin(self, a) -> None:
        if isinstance(a, _Group):
            a.time = 0.0
            if a.succession:
                self.activate(a, 0)
                return
            if a.suspends and a.model.group is not None:
                self.animation(SUSPEND, a, subject=a.model.group)
                self.suspend(a.model.group)
            for m in a.members:
                self.begin(m)
            return
        # born in the order the release's `begin` makes them (`live_copies`' table: a transform's target and
        # its copy, a write's outline, a fade-transform's ending copy, then `Animation.begin`'s starting
        # copy), whatever order its `update_mobjects` later calls them in (the table's); a "given" target
        # is the author's, which carries no updater (`build`), and the copy begin makes of it is born so
        made_at_begin = [c for c in a.row.copies if c[2] == "begin" or c[1:] == ("target_copy", "given")]
        for attribute, kind, made in sorted(made_at_begin, key=lambda c: c[0] == "starting_mobject"):
            if made == "given":  # Manim's `target_mobject.copy()` of the author's target
                self.born(a, kind, attribute, self._target(a.model))
            elif kind == "target_copy" and "target_mobject" in a.copies:  # Manim's `target_mobject.copy()`
                from .schedule import CopyRef

                target = CopyRef(a.item, a.member, "target", None)
                a.copies[attribute] = self.recopy(a, a.copies["target_mobject"], kind, attribute, source=target)
            else:
                a.copies[attribute] = self.copy(a, a.subject, kind, attribute)
        if a.suspends and a.subject is not None:
            self.animation(SUSPEND, a, subject=a.subject)
            self.suspend(a.subject)
        self.animation(BEGIN, a, subject=a.subject, alpha=0.0)  # its interpolate(0), after its copies and suspend

    def update_mobjects(self, a, dt: float) -> None:
        if isinstance(a, _Group):
            if a.succession:
                if a.active is not None:
                    self.update_mobjects(a.members[a.active], dt)
                return
            for m, b, f in zip(a.members, a.begun, a.finished):
                if b and not f:
                    self.update_mobjects(m, dt)
            return
        for attribute, _, _ in a.row.copies:
            cp = a.copies.get(attribute)
            if cp is not None:
                self.update_copy(cp, dt)

    def interpolate(self, a, alpha: float, j: int) -> None:
        """Manim's `interpolate`, for its control alone: a group's masks and a `Succession`'s
        hand-offs, in the release's arithmetic (`AnimationGroup.interpolate`,
        `Succession.interpolate`)."""
        if not isinstance(a, _Group):
            self.animation(INTERPOLATE, a, subject=a.subject, j=j, alpha=float(alpha))
            return
        model = a.model
        tau = float(model.rate_func(alpha)) * model.max_end_time
        timings = model.timings
        if a.succession:
            while a.active is not None and tau >= timings[a.active][1]:
                self.next_member(a, j)
            if a.active is not None:
                start = timings[a.active][0]
                m = a.members[a.active]
                rt = m.run_time
                self.interpolate(m, (tau - start) / rt if rt != 0.0 else 1.0, j)
            return
        back = tau < a.time
        for i, (s, e) in enumerate(timings):
            now_begun, now_finished = tau >= s, tau > e
            if (a.begun[i] or now_begun) and (not a.finished[i] or not now_finished):
                zero = e - s == 0
                sub = (tau - s) / ((e - s) if not zero else 1.0)
                if back:
                    sub = 0.0 if (sub < 0 or zero) else sub
                else:
                    sub = 1.0 if (sub > 1 or zero) else sub
                self.interpolate(a.members[i], sub, j)
            a.begun[i], a.finished[i] = now_begun, now_finished
        a.time = tau

    def activate(self, g: _Group, k: int, j: int | None = None) -> None:
        """Manim's `Succession.update_active_animation(k)`: member k set up and begun (its set-up
        on the lists, `scenelist`'s frame event, when mid-play), or none past the last."""
        if j is not None:
            self.lists("frame", (j, 0, g.model, k))
        if k >= len(g.members):
            g.active = None
            return
        g.active = k
        self.animation(SETUP, g.members[k])
        self.begin(g.members[k])

    def next_member(self, g: _Group, j: int | None) -> None:
        """Manim's `Succession.next_animation`: the active member finishes, the next begins."""
        self.finish(g.members[g.active])
        self.activate(g, g.active + 1, j)

    def finish(self, a) -> None:
        if isinstance(a, _Group):
            if a.succession:
                while a.active is not None:
                    self.finish(a.members[a.active])
                    k = a.active + 1
                    a.active = k if k < len(a.members) else None
                    if a.active is not None:
                        self.animation(SETUP, a.members[a.active])
                        self.begin(a.members[a.active])
                return
            for m in a.members:
                self.finish(m)
            a.begun, a.finished = [True] * len(a.members), [True] * len(a.members)
            if a.suspends and a.model.group is not None:
                phase, self.phase = self.phase, "finish_resume"
                self.animation(RESUME, a, subject=a.model.group)
                self.resume(a.model.group)
                self.phase = phase
            return
        self.animation(FINISH, a, subject=a.subject, alpha=1.0)  # its interpolate(1)
        if a.suspends and a.subject is not None:
            phase, self.phase = self.phase, "finish_resume"
            self.animation(RESUME, a, subject=a.subject)
            self.resume(a.subject)
            self.phase = phase

    def cleanup(self, a) -> None:
        """A top-level animation's `clean_up_from_scene`, then, inside it, each fade-out leaf's
        interpolate at 0 in the order its groups clean up their members: a `FadeOut` removes its
        object, then interpolates at 0 from its copies as they now stand (`fading.py:190-192`;
        `composition.py:110-115`), a value event like any other."""
        self.animation(CLEANUP, a, subject=getattr(a, "subject", None))
        self._restore(a)

    def _restore(self, a) -> None:
        from .fading import FadeOut

        if isinstance(a, _Group):
            for m in a.members:
                self._restore(m)
        elif isinstance(a.item, FadeOut):  # by class, so a subclass restores as the release's does
            self.animation(INTERPOLATE, a, subject=a.subject, alpha=0.0)

    # -- the lists (V3's model) ------------------------------------------------------------
    def lists(self, kind: str, data=None) -> None:
        """One of the play's events on the lists, by the scene-list model (`scenelist._apply`),
        unless the model stopped before it; a raise of the model stops the lists there."""
        SL = self.model.SL
        if self.lists_stopped:
            return
        try:
            index, self.events = self.events, self.events + 1
            got = self.model.apply(kind, self.play, data, self.sl, index, 1.0 / self.T, self.edits is not None)
            if got and kind != "frame":
                self.edits.setdefault((id(self.play.item), kind), []).extend(got)
        except (SL.ManimRaises, SL.Unmodelled):
            self.stop()
            return
        self.ever_on |= self.sl.get_mobject_family_members()

    def stop(self) -> None:
        """The scene-list model stops here (the frame-clock plan's section 10, "Membership past a
        stop of the scene-list model"): an object listed at the stop stays listed, no exit past it
        seen; one listed before and gone at the stop stays off; a handle never listed before the
        stop whose updaters run past it is refused (`_refuse_unlisted`)."""
        self.lists_stopped = True
        on = self.sl.get_mobject_family_members()
        for run in self.schedule.runs():
            h = run.handle
            if id(h) in on or id(h) in self.ever_on:
                continue
            if self._ends_after(run):
                self._refuse_unlisted(h, run)

    def _ends_after(self, run) -> bool:
        from palladion.timeline.animation import played

        if run.end.item is None:
            return run.end.which == "end"
        _, spans = _flattened(self.c)
        return spans.get(id(played(run.end.item)), (0, 0))[1] > self.at

    def _refuse_unlisted(self, h, run) -> None:
        from .updaters import UpdaterRefused, _updater_name, _where, clock_only, exact_remedy

        fn, site = run.entries[0][1], run.entries[0][2]
        stop = self.c.on_lists(h).stop
        fact = getattr(stop, "fact", None) or "it plays a class or a step it does not port"
        raise clock_only(UpdaterRefused(
            f"{_updater_name(fn)}, attached to {h!r} at {_where(site)}, runs while {h!r} is on Manim's scene list, "
            f"and this build cannot tell when {h!r} first comes onto Manim's scene list ({fact}), so under Manim's "
            "frame clock "
            f"(frame_clock='manim') this build cannot place Manim's calls of it. {exact_remedy(self.c)}"))

    # -- the scene ---------------------------------------------------------------------------
    def run(self) -> None:
        from palladion.timeline.animation import Parallel, Wait, played

        SL = self.model.SL
        self.at = self._next_positive(-1)
        self.start()
        n_item = 0
        for i, child in enumerate(self.kids):
            if self._zero(child):
                self.at = self._next_positive(i)
                self.item = n_item - 0.5
                self.maker = i
                self.body(child)
                self.maker = None
                continue
            self.at, self.item = i, float(n_item)
            self.child_frames[i] = self.frame
            n = self.c.frames(child)
            if not self.lists_stopped and not self._reached(child):
                self.stop()
            if isinstance(child, Wait):
                self.play = SL.Play(SL.Wait(float(child.run_time), item=child), item=child)
                self.event(ADD_PASS, anim=child)
                self.lists("begin")
                if not self.c.static(child):
                    self.phase, self.side = "wait_entry", "after"
                    self.scene_pass(0.0)
                    self.frames(child, [], n)
                    self.end([])
                else:  # a frozen wait: its picture repeated, with no pass and no finish (`cairo_renderer.py:108-120`)
                    self.event(DRAW, anim=child, count=n)
                    self.event(LISTS_END, anim=child)
                    self.lists("end")
                    self.frame += n
                n_item += 1
                continue
            leaves = [played(x) for x in child.items] if isinstance(child, Parallel) else [child]
            models = [SL.animation_of(x) for x in leaves]
            self.play = SL.Play(*models, item=child)
            anims = [self.build(m) for m in models]
            branches = []
            for k, a in enumerate(anims):
                self.place(a, (k,))
                branches.extend(self.register(a))
            if isinstance(child, Parallel):  # a clip the compile stretches over the whole child is a branch's
                self.places.setdefault(id(child), (self.item, (), tuple(branches), child))
            for a in anims:
                self.construct(a)
            # the add pass and every set-up on the lists at once, before the begins (the model's "begin"):
            # a set-up changes membership, which only the frames' passes read, never a begin
            self.event(ADD_PASS, anim=child)
            self.lists("begin")
            for a in anims:
                self.animation(SETUP, a)
                self.begin(a)
            self.frames(child, anims, n)
            self.end(anims)
            n_item += 1
        self.at, self.item = len(self.kids), n_item - 0.5
        self.event(END)  # sealed: a stream cut short at its tail lacks it

    def frames(self, child, anims: list, n: int) -> None:
        last = 0.0
        for j in range(n):
            t = j * self.T
            dt = t - last
            last = t
            self.phase, self.side = "frame", ("after" if j == 0 else None)
            self.j = j
            for a in anims:
                self.update_mobjects(a, dt)
                self.interpolate(a, t / a.run_time if a.run_time else 1.0, j)
            self.scene_pass(dt)
            self.event(DRAW, anim=child, j=j)  # the frame's picture, after its pass (`scene.py:1371`)
            self.frame += 1
        self.j = None

    def end(self, anims: list) -> None:
        """Each top-level animation finishes and is cleaned up before the next finishes
        (`scene.py:1376-1378`), then the after-loop pass. The clean-ups' list effects are the
        model's one "end" event, applied once the last is cleaned up: a clean-up changes
        membership, which only the after-loop pass reads, not a later finish's resume (its
        recursion walks members, `members`, which a clean-up leaves as they were)."""
        self.phase, self.side = "finish_resume", "before"
        for a in anims:
            self.finish(a)
            self.cleanup(a)
        self.event(LISTS_END)
        self.lists("end")
        self.phase = "after_loop"
        self.scene_pass(0.0)

    def body(self, item) -> None:
        """A child of zero length between two plays: an updater item, or `Add` and `Remove` of
        no length on the lists."""
        from .updaters import _family, _UpdaterItem

        SL = self.model.SL
        self.phase, self.side = None, None
        self.event(BODY, anim=item, subject=getattr(item, "mobject", None), maker=self.maker)
        if isinstance(item, _UpdaterItem):
            h, fn = item.mobject, item.update_function
            if item.kind == "add":
                fns = self.ups.setdefault(id(h), [])
                self.keep[id(h)] = h
                fns.append(fn) if item.index is None else fns.insert(item.index, fn)
                if getattr(item, "call_updater", False):
                    self.phase = "call_updater"
                    self.call(h, fn, h, 0.0, "original", _occ(fns, fn, item.index))
            elif item.kind == "remove":
                self.ups[id(h)] = [f for f in self.ups.get(id(h), ()) if not f == fn]
            elif item.kind == "clear":
                for m in _family(h, item.recursive):
                    self.ups[id(m)] = []
            elif item.kind == "suspend":
                for m in _family(h, item.recursive):
                    self.susp[id(m)] = True
                    self.keep[id(m)] = m
            elif item.kind == "resume":
                self.phase = "body_resume"
                self.event(RESUME, anim=item, subject=h, maker=self.maker)
                if item.recursive:
                    self.resume(h)
                else:  # `resume_updating(recursive=False)`: `update(dt=0, recursive=False)`
                    self.susp.pop(id(h), None)
                    self.update(h, 0.0, recursive=False)
            return
        if self.model.between(item):
            self.play = SL.Play(SL.SceneAdd(item.mobject, item=item), item=item)
        elif self.model.scene_remove(item):
            self.play = SL.Play(SL.SceneRemove(item.mobject, item=item), item=item)
        else:
            return
        self.lists("begin")
        self.lists("end")

    def _zero(self, child) -> bool:
        length = getattr(child, "length", None)
        return length is not None and length[0] == "fixed" and length[1] == 0

    def _next_positive(self, i: int) -> int:
        for k in range(i + 1, len(self.kids)):
            if not self._zero(self.kids[k]):
                return k
        return len(self.kids)

    def _reached(self, child) -> bool:
        """Whether the scene-list model applied this play's begin (`Compiler.model_reached`).
        A raise of the read is the compile's error and propagates: it never counts as reached."""
        from palladion.timeline.animation import Parallel, played

        first = played(child.items[0]) if isinstance(child, Parallel) and child.items else child
        return self.c.model_reached(first, "begin") or self.c.model_reached(child, "begin")
