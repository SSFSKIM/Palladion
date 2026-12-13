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
   `ResumeUpdating` (Manim's recursive resume, calling at its instant), and `Add` and `Remove`
   of no length on the lists; then, before a wait that is not static
   (`Compiler.static`), the scene's pass at `dt` 0, before the wait's first frame. A static
   wait calls nothing.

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

import weakref
from dataclasses import dataclass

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


# -- the trace: one per schedule ----------------------------------------------------------------

_TRACES: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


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
    golden writes them."""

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


class _Trace:
    def __init__(self, schedule):
        from .schedule import Call

        self.schedule = schedule
        compiler = schedule.compiler
        self.kids, self.spans = _flattened(compiler)
        loop = _Loop(compiler, schedule, self.kids)
        loop.run()
        self.records: list = loop.records
        self.child_frames = loop.child_frames  # index -> first frame (positive children), and the end
        self.total = loop.frame
        self.frames: dict = {}
        by_handle: dict = {}
        for r in schedule.runs():
            by_handle.setdefault(id(r.handle), []).append(r)
        self._ranges = {id(r): self._range(r) for r in schedule.runs()}
        for rec in self.records:
            run = self._covering(by_handle.get(id(rec.handle), ()), rec)
            if run is None:
                continue
            key = next(k for k, f, _ in run.entries if f == rec.fn)
            out = self.frames.setdefault(rec.frame, [])
            out.append((run, Call(rec.dt, rec.bound, rec.phase, rec.side, key, len(out))))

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

    def _covering(self, runs, rec):
        for r in runs:
            a, b = self._ranges[id(r)]
            if a <= rec.at < b and any(f == rec.fn for _, f, _ in r.entries):
                return r
        return None

    def boundary_frame(self, index: int) -> int:
        """The first frame of the first root child of positive length at or after `index`, or
        the scene's frame count."""
        for i in range(index, len(self.kids)):
            if i in self.child_frames:
                return self.child_frames[i]
        return self.total


# -- the release's loop, executed ------------------------------------------------------------

class _Copy:
    """A copy a play made of an object's family (Manim's `Mobject.copy`): its updaters and
    suspended flag as they stood when it was made, and its members' copies."""

    __slots__ = ("source", "fns", "suspended", "kids", "bound", "role")

    def __init__(self, source, fns, suspended, kids, bound, role):
        self.source, self.fns, self.suspended, self.kids = source, fns, suspended, kids
        self.bound, self.role = bound, role


class _Leaf:
    """A top-level or member animation that is not a group: its SDK item, the model's
    animation (`scenelist`), its row of the table and its copies once made."""

    def __init__(self, model, item, row, suspends, subject):
        self.model, self.item, self.row, self.suspends, self.subject = model, item, row, suspends, subject
        self.copies: dict = {}  # attribute -> _Copy (or None: a copy that carries no updater)
        self.run_time = float(model.run_time)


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


class _Loop:
    def __init__(self, compiler, schedule, kids):
        from palladion.timeline import listpresence as LP

        self.c, self.schedule, self.kids = compiler, schedule, kids
        self.T = 1.0 / float(compiler.s.frame_rate)  # Manim's 1 / fps over its float frame rate
        self.records: list = []
        self.child_frames: dict = {}
        self.frame = 0
        self.at = 0
        self.item = -0.5
        self.phase, self.side = None, None
        self.ups: dict = {}  # id(object) -> its updaters in Manim's list order
        self.susp: dict = {}  # id(object) -> Manim's `updating_suspended`
        self.keep: dict = {}
        handles = {id(r.handle): r.handle for r in schedule.runs()}
        for h in handles.values():
            self._start(h)
        self.with_updaters = set(self.ups)
        self.sl = LP._lists(compiler.s)  # the lists before the timeline, as the model starts from them
        self.sl._guarded = True
        self.sl._open = set()
        self.sl._pads, self.sl._reversed = {}, {}
        self.sl._fg_start = [(f, self.sl.family(f)) for f in self.sl.foreground_mobjects]
        self.sl._marks = None
        self.lists_stopped = False
        self.plans: dict = {}

    # -- updaters and suspension, on objects and copies ----------------------------------
    def _start(self, h) -> None:
        """`h`'s updaters and suspended flag before the first play, from its calls."""
        from .updaters import _events

        fns: list = []
        susp = False
        for e in _events(h):
            if e.kind == "add":
                fns.append(e.fn) if e.index is None else fns.insert(e.index, e.fn)
            elif e.kind == "remove":
                fns = [f for f in fns if not f == e.fn]
            elif e.kind == "clear":
                fns = []
            elif e.kind == "suspend":
                susp = True
            elif e.kind == "resume":
                susp = False
        self.ups[id(h)], self.keep[id(h)] = fns, h
        if susp:
            self.susp[id(h)] = True

    def members(self, obj) -> tuple:
        return tuple(self.sl.submobjects(obj))

    def call(self, handle, fn, bound, dt: float, role: str) -> None:
        from .updaters import _takes_dt

        self.records.append(Record(self.frame, self.at, self.phase, self.side, handle, fn, bound,
                                   float(dt) if _takes_dt(fn) else None, self.item, role))

    def update(self, obj, dt: float) -> None:
        """Manim's `Mobject.update(dt)` on an object: nothing while it is suspended, else its
        updaters in list order, then its members'."""
        if self.susp.get(id(obj)):
            return
        for fn in list(self.ups.get(id(obj), ())):
            self.call(obj, fn, obj, dt, "original")
        for m in self.members(obj):
            self.update(m, dt)

    def update_copy(self, cp: _Copy, dt: float) -> None:
        if cp.suspended:
            return
        for fn in cp.fns:
            self.call(cp.source, fn, cp.bound, dt, cp.role)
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

    def copy(self, leaf: _Leaf, obj, kind: str, attribute: str, path=()):
        from .schedule import CopyRef

        if not self.carries(obj):
            return None
        name = LC.manim_name(leaf.item)
        role = f"{name}.{attribute}" + (" member" if path else "")
        kids = [k for k in (self.copy(leaf, m, kind, attribute, path + (i,)) for i, m in enumerate(self.members(obj)))
                if k is not None]
        return _Copy(obj, list(self.ups.get(id(obj), ())), bool(self.susp.get(id(obj))), kids,
                     CopyRef(leaf.item, leaf.subject, kind, path or None), role)

    def recopy(self, leaf: _Leaf, cp: _Copy | None, kind: str, attribute: str, path=()):
        """A copy of a copy (Manim's `target_copy`, `target_mobject.copy()`): the same updaters and
        suspended flags, bound as the new copy."""
        from .schedule import CopyRef

        if cp is None:
            return None
        role = f"{LC.manim_name(leaf.item)}.{attribute}" + (" member" if path else "")
        kids = [self.recopy(leaf, k, kind, attribute, path + k.bound.path[len(path):len(path) + 1])
                for k in cp.kids]
        return _Copy(cp.source, list(cp.fns), cp.suspended, kids, CopyRef(leaf.item, leaf.subject, kind, path or None),
                     role)

    # -- the scene's pass ------------------------------------------------------------------
    def scene_pass(self, dt: float) -> None:
        for m in list(self.sl.mobjects):
            self.update(m, dt)

    # -- animations ------------------------------------------------------------------------
    def build(self, model):
        """The executed form of a model animation: a `_Group` for a group, a `_Leaf` otherwise,
        refused where an updater reaches what it copies and the table does not bind it."""
        from palladion.timeline import scenelist as SL

        item = model.item
        if isinstance(model, SL.ChangeSpeed):
            self._unbound(model, "ChangeSpeed", "rescales the time it hands what it holds")
            return self.build(model.animations[0])
        if isinstance(model, SL.AnimationGroup) and not isinstance(model, SL.TransformMatchingShapes):
            members = [self.build(m) for m in model.animations]
            suspends = bool(getattr(item, "suspend_mobject_updating", True)) if item is not None else True
            return _Group(model, item, members, isinstance(model, SL.Succession), suspends)
        name = LC.manim_name(item) if item is not None else "Wait"
        row = LC.TABLE.get(name)
        subject = model.mobject
        if row is None:
            what = LC.UNBOUND.get(name, "copies of its object this build has no record of")
            self._unbound(model, name, f"makes {what}")
            row = LC.Row(True, ())
        suspends = getattr(item, "suspend_mobject_updating", None) if item is not None else None
        return _Leaf(model, item, row, row.suspends if suspends is None else bool(suspends), subject)

    def _unbound(self, model, name: str, what: str) -> None:
        """Refused where an updater is attached in the family of what `model` animates."""
        from palladion.timeline.animation import played

        from .updaters import UpdaterRefused, _play, _where

        objs = [model.mobject, getattr(played(model.item), "target_mobject", None) if model.item is not None
                else None]
        for obj in objs:
            if obj is None or not self.carries(obj):
                continue
            item = model.item
            raise UpdaterRefused(
                f"{_play(item)} at {_where(item.site)} {what}, and an updater is attached to {obj!r} or one of its "
                f"members: under Manim's frame clock (frame_clock='manim') this build places Manim's calls only on "
                f"the copies it has a record of for {name}. Build the scene without frame_clock='manim'.")

    def construct(self, a) -> None:
        if isinstance(a, _Group):
            for m in a.members:
                self.construct(m)
            return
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
                self.suspend(a.model.group)
            for m in a.members:
                self.begin(m)
            return
        for attribute, kind, made in a.row.copies:
            if made != "begin":
                continue
            if kind == "target_copy" and "target_mobject" in a.copies:  # Manim's `target_mobject.copy()`
                a.copies[attribute] = self.recopy(a, a.copies["target_mobject"], kind, attribute)
            else:
                a.copies[attribute] = self.copy(a, a.subject, kind, attribute)
        if a.suspends and a.subject is not None:
            self.suspend(a.subject)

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
                        self.begin(a.members[a.active])
                return
            for m in a.members:
                self.finish(m)
            a.begun, a.finished = [True] * len(a.members), [True] * len(a.members)
            if a.suspends and a.model.group is not None:
                phase, self.phase = self.phase, "finish_resume"
                self.resume(a.model.group)
                self.phase = phase
            return
        if a.suspends and a.subject is not None:
            phase, self.phase = self.phase, "finish_resume"
            self.resume(a.subject)
            self.phase = phase

    # -- the lists (V3's model) ------------------------------------------------------------
    def lists(self, kind: str, data=None) -> None:
        """One of the play's events on the lists, by the scene-list model (`scenelist._apply`),
        unless the model stopped before it; a raise of the model stops the lists there."""
        from palladion.timeline import scenelist as SL

        if self.lists_stopped:
            return
        try:
            SL._apply(SL._Event(kind, self.play, self.play, data), self.sl, self.plans, 1.0 / self.T)
        except (SL.ManimRaises, SL.Unmodelled):
            self.lists_stopped = True

    # -- the scene ---------------------------------------------------------------------------
    def run(self) -> None:
        from palladion.timeline import scenelist as SL
        from palladion.timeline.animation import Parallel, Wait, played

        n_item = 0
        for i, child in enumerate(self.kids):
            if self._zero(child):
                self.at = self._next_positive(i)
                self.item = n_item - 0.5
                self.body(child)
                continue
            self.at, self.item = i, float(n_item)
            self.child_frames[i] = self.frame
            n = self.c.frames(child)
            if not self.lists_stopped and not self._reached(child):
                self.lists_stopped = True
            if isinstance(child, Wait):
                self.play = SL.Play(SL.Wait(float(child.run_time), item=child), item=child)
                self.lists("begin")
                if not self.c.static(child):
                    self.phase, self.side = "wait_entry", "after"
                    self.scene_pass(0.0)
                    self.frames(child, [], n)
                    self.end([])
                else:
                    self.lists("end")
                    self.frame += n
                n_item += 1
                continue
            leaves = [played(x) for x in child.items] if isinstance(child, Parallel) else [child]
            models = [SL.animation_of(x) for x in leaves]
            self.play = SL.Play(*models, item=child)
            anims = [self.build(m) for m in models]
            for a in anims:
                self.construct(a)
            self.lists("begin")
            for a in anims:
                self.begin(a)
            self.frames(child, anims, n)
            self.end(anims)
            n_item += 1
        self.at, self.item = len(self.kids), n_item - 0.5

    def frames(self, child, anims: list, n: int) -> None:
        last = 0.0
        for j in range(n):
            t = j * self.T
            dt = t - last
            last = t
            self.phase, self.side = "frame", ("after" if j == 0 else None)
            for a in anims:
                self.update_mobjects(a, dt)
                self.interpolate(a, t / a.run_time if a.run_time else 1.0, j)
            self.scene_pass(dt)
            self.frame += 1

    def end(self, anims: list) -> None:
        self.phase, self.side = "finish_resume", "before"
        for a in anims:
            self.finish(a)
        self.lists("end")
        self.phase = "after_loop"
        self.scene_pass(0.0)

    def body(self, item) -> None:
        """A child of zero length between two plays: an updater item, or `Add` and `Remove` of
        no length on the lists."""
        from palladion.timeline import scenelist as SL

        from .updaters import _family, _UpdaterItem

        self.phase, self.side = None, None
        if isinstance(item, _UpdaterItem):
            h, fn = item.mobject, item.update_function
            if item.kind == "add":
                fns = self.ups.setdefault(id(h), [])
                self.keep[id(h)] = h
                fns.append(fn) if item.index is None else fns.insert(item.index, fn)
                if getattr(item, "call_updater", False):
                    self.phase = "call_updater"
                    self.call(h, fn, h, 0.0, "original")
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
                if item.recursive:
                    self.resume(h)
                else:
                    self.susp.pop(id(h), None)
                    self.update(h, 0.0)
            return
        if SL._between(item):
            self.play = SL.Play(SL.SceneAdd(item.mobject, item=item), item=item)
        elif SL._scene_remove(item, True):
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
        """Whether the scene-list model applied this play's begin (`Compiler.model_reached`)."""
        from palladion.timeline.animation import Parallel, played

        first = played(child.items[0]) if isinstance(child, Parallel) and child.items else child
        try:
            return self.c.model_reached(first, "begin") or self.c.model_reached(child, "begin")
        except (RuntimeError, ValueError):
            return True
