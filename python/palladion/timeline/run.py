"""The play's run, its event half (C3 `AD18` §3.1, pulled forward by the release-spans page).

The compile runs the pinned release's play loop once over the timeline's root children, each a play, on the frames
the build's solve gives them (`AD18` B3), and records what the release does to each object's suspension flag and to
the animations' starting copies: begins, finishes, suspends, resumes, copies made and copies called. Its first
output is `Compiler.release_spans` (the release-spans page, `docs/doperpowers/plans/2026-12-13-p1-c3-v3-release-
spans.md`): the frames on which the release's flag holds a node at the scene's update pass. `Compiler.release_calls`
joins the flag with where the scene's list holds the object (`Compiler.on_lists`, `AD17`'s model) and with the
copies' call frames; `Compiler.release_parity` sets the flag against `suspension_spans`. Stage 1 of `AD18` adds the
list half to the same run.

The control flow is a port of the release's methods, executed on concrete numbers (`AD18` B2): `Scene.begin_animations`,
`play_internal`'s loop and its finish pass, `Scene.update_to_time`; `Animation.begin`, `finish` and `update_mobjects`;
`suspend_updating` and `resume_updating`; `AnimationGroup`'s and `Succession`'s `begin`, `interpolate`, `finish`,
`update_mobjects` and `next_animation` (`manim/animation/composition.py`, CE 0.20.1), in float64 as the release
computes them. A play's frames are its solved frames: its begin pass at its first, frame j of its loop at its first
plus j, its finish pass at its end. Inside one play the run does the release's per-frame arithmetic and nothing else.

How the timeline is the release's (`AD18` §3.6): the root children are plays (a `Sequential` reached only through
`Sequential`s from the root is flattened); a play that is a `Parallel` plays its items as top-level animations, any
other is one; below them a `Sequential` is a `Succession` and a `Parallel` an `AnimationGroup`, both structural (no
group of their own, no suspension), and the SDK's `AnimationGroup`, `Succession`, `LaggedStart` and `LaggedStartMap`
are the release's. A play whose times no Manim script can write (an anchor, an elastic length, a narration) runs on
its solved events (the page's item 4): each item's length is its solved one, and an item that starts after the item
before it ends, or after its `Parallel` starts, waits the solved difference first, as `Succession(Wait(d), item)`.

What the run cannot answer is `Unknown`, with its reason (the page's item 5): a frame the windows route does not
prove, `frame_clock="manim"`, a class whose phases no record pins (`ADMITTED`; `AD18` B7), and a play whose solved
frame count differs from the release's for the same run time; for `release_calls`' calls on the object, where the
scene-list model stops. An `Unknown` belongs to the nodes it can reach: every node in the family of an animation of
the play it is found in, over the whole scene.

Not modelled here, and not part of the flag: the zero-step calls of a resume (each level calls its subtree again,
`AD18` §3.1 step 3) and the after-loop and wait-entry rounds (a play's first update is: its frame is in `firsts`),
how many copies an animation calls (a `Transform` calls three; the run records the frames, from the starting copy),
and the updaters' own calls. A run of a membership edit (a morph's alignment, a replacement) is not admitted
(`ADMITTED`)."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import NamedTuple

import numpy as np

from . import solve
from .animation import Animation, Parallel, Sequential, played
from .composition import AnimationGroup, Succession

# Classes whose phases recorded runs of the pinned release pin (AD18 B7): what begin and finish do to the flag and
# which copies they call (the release-spans runs ledger and V10's release-parity grid). A leaf of another class that
# acts on a node makes its play's answers `Unknown`; a class the release plays as a group the SDK plays as one leaf
# (`TransformMatchingShapes`, an `AnimationGroup` of its matched parts in the release) stays off this list until it
# is ported as that group.
ADMITTED = frozenset({"Wait", "Indicate", "FadeIn", "FadeOut", "AnimationBuilder"})


@dataclass(frozen=True)
class Unknown:
    """The run has no concrete answer here: `reason` says why, naming the item and frames."""

    reason: str


@dataclass(frozen=True)
class Event:
    """One event of the run. `frame` is the solved frame it belongs to (the begin pass at a play's first frame, the
    loop's frame j at the first plus j, the finish pass at the play's end); `seq` its place in the release's order;
    `kind` one of begin, finish, suspend, resume, copy_made, copy_called; `item` the SDK item running it; `nodes` the
    ids of the nodes it acts on (a suspend's or resume's family, a copy's live nodes); `changed`, for a suspend or
    resume, the ids whose flag it changed."""

    frame: int
    seq: int
    kind: str
    item: object
    nodes: frozenset = frozenset()
    changed: frozenset = frozenset()


@dataclass
class Run:
    """The run's output: its events in the release's order, and the `Unknown` each node's answer is, where it is."""

    events: list = field(default_factory=list)
    unknown: dict = field(default_factory=dict)  # node id -> Unknown
    everything: Unknown | None = None  # an Unknown for every node (Manim's frame clock)
    firsts: frozenset = frozenset()  # each play's first frame, where the release's every call has dt 0
    begun: dict = field(default_factory=dict)  # id(item) -> the frame of its first begin

    def spans(self, node) -> list | Unknown:
        """`[(start_frame, end_frame, opener, closer)]`: the maximal runs of frames on which the flag holds `node` at
        the scene's update pass (the state after the last event at or before the frame), each with the item whose
        suspend opened it and the item whose resume closed it; or the node's `Unknown`."""
        if self.everything is not None:
            return self.everything
        got = self.unknown.get(id(node))
        if got is not None:
            return got
        nid = id(node)
        index = self.__dict__.get("_flags")
        if index is None:  # node id -> its suspends and resumes in order, made once for every ask
            index = self.__dict__["_flags"] = {}
            for e in self.events:
                if e.kind in ("suspend", "resume"):
                    for n in e.nodes:
                        index.setdefault(n, []).append(e)
        final: dict = {}  # frame -> (state, last setter, last clearer)
        state = False
        for e in index.get(nid, ()):
            setter, clearer = final.get(e.frame, (None, None, None))[1:]
            state = e.kind == "suspend"
            if nid in e.changed:
                if state:
                    setter = e.item
                else:
                    clearer = e.item
            final[e.frame] = (state, setter, clearer)
        out, cur, start, opener = [], False, None, None
        for f in sorted(final):
            st, setter, clearer = final[f]
            if st and not cur:
                cur, start, opener = True, f, setter
            elif not st and cur:
                out.append((start, f, opener, clearer))
                cur = False
            elif st and cur and setter is not None and clearer is not None:
                pass  # cleared and set again on one frame: the flag holds at the update pass, one run
        if cur:
            raise RuntimeError("internal: a suspension the run never resumed")
        return out


    def copy_frames(self, node) -> list | Unknown:
        """`[(start, end)]`: the maximal runs of frames on which an animation calls its copies of `node`'s updaters
        (`Animation.update_mobjects`, before the frame's `interpolate`), or the node's `Unknown`."""
        if self.everything is not None:
            return self.everything
        got = self.unknown.get(id(node))
        if got is not None:
            return got
        index = self.__dict__.get("_copies")
        if index is None:  # node id -> the frames its copies are called on, made once for every ask
            index = self.__dict__["_copies"] = {}
            for e in self.events:
                if e.kind == "copy_called":
                    for n in e.nodes:
                        index.setdefault(n, set()).add(e.frame)
        return _runs(index.get(id(node), set()))


@dataclass(frozen=True)
class Calls:
    """`Compiler.release_calls`: the frames on which the pinned release calls a handle's updaters, as maximal
    `[start, end)` runs. `original`: the scene's update pass calls them on the object itself, where the object is in
    the family of the scene's list and its flag is clear. `copies`: an animation calls them on its copies of it.
    `firsts`: each play's first frame, where every call the release makes has dt 0. Either list is an `Unknown`
    where the run, or for `original` the scene-list model (`Compiler.on_lists`), has no answer."""

    original: list | Unknown
    copies: list | Unknown
    firsts: frozenset


def calls(compiler, run: Run, handle) -> Calls:
    """`Compiler.release_calls`' answer for `handle` from the compile's run."""
    node = handle.node
    copies = run.copy_frames(node)
    flag = run.spans(node)
    if isinstance(flag, Unknown):
        return Calls(flag, copies, run.firsts)
    lists = compiler.on_lists(handle)
    if lists.stop is not None:
        return Calls(Unknown(f"the scene-list model stops ({lists.stop.fact}), so where the scene's list holds the "
                             "object is not known"), copies, run.firsts)
    present: set = set()
    try:
        total = _frame(compiler, run, compiler.root_item, "end")
        for span in lists.spans:
            on = _edge_frame(compiler, run, span.on)
            off = total if span.off is None else _edge_frame(compiler, run, span.off)
            present.update(range(on, off))
    except _Unknowable as e:
        return Calls(Unknown(e.reason), copies, run.firsts)
    held = {f for s, e, *_ in flag for f in range(s, e)}
    return Calls(_runs(present - held), copies, run.firsts)


def _frame(compiler, run: Run, item, which: str) -> int:
    try:
        return compiler.solved_frame(item, which)
    except (solve.WindowsRouteUnanswered, ValueError) as e:
        raise _Unknowable(str(e)) from e


def _edge_frame(compiler, run: Run, edge) -> int:
    """The frame of an `on_lists` edge: a play's begin at its first frame, a `Succession` member's set-up where the
    run begins it, a play's clean-up at the frame after its last."""
    item = played(edge.item)
    if edge.at == "setup":
        got = run.begun.get(id(item))
        if got is not None:
            return got
        return _frame(compiler, run, item, "start")
    if item is played(compiler.root_item) and edge.at == "begin":
        return 0
    return _frame(compiler, run, item, "start" if edge.at == "begin" else "end")


def _runs(frames: set) -> list:
    out: list = []
    for f in sorted(frames):
        if out and out[-1][1] == f:
            out[-1] = (out[-1][0], f + 1)
        else:
            out.append((f, f + 1))
    return out


class Parity(NamedTuple):
    """`Compiler.release_parity`'s answer for one of `suspension_spans`' spans: `verdict` "proved", "differs" or
    "unknown" (with `why`); `closer` and `release_end`, the item closing and the frame ending the release's span
    that holds the compile's span's first frame."""

    items: list
    interval: object
    verdict: str
    closer: object
    release_end: int | None
    why: str | None


class _Unknowable(Exception):
    def __init__(self, reason: str):
        super().__init__(reason)
        self.reason = reason


# -- the release's animations, ported ----------------------------------------------------------------------------
class _A:
    """`Animation`: begin makes the starting copy, then suspends its object's family; finish resumes it."""

    def __init__(self, run: _Runner, sdk, run_time: float, family: frozenset, suspend: bool, copy: bool = True):
        self.r, self.sdk, self.run_time = run, sdk, float(run_time)
        self.family, self.suspend, self.copy = family, suspend, copy
        self.copy_live: frozenset = frozenset()

    def begin(self) -> None:
        if self.copy:  # create_starting_mobject: a copy of the object as it is, its flags with it
            self.copy_live = frozenset(n for n in self.family if not self.r.flag.get(n, False))
            self.r.emit("copy_made", self.sdk, self.copy_live)
        self.r.emit("begin", self.sdk)
        if self.suspend:
            self.r.suspend(self.sdk, self.family)

    def finish(self) -> None:
        self.r.emit("finish", self.sdk)
        if self.suspend:
            self.r.resume(self.sdk, self.family)

    def interpolate(self, alpha: float) -> None:
        pass

    def update_mobjects(self, dt: float) -> None:
        if self.copy and self.copy_live:  # the starting copy's updaters, where it was made live
            self.r.emit("copy_called", self.sdk, self.copy_live)


class _Wait(_A):
    """`Wait`: no object, nothing begun or finished on one."""

    def __init__(self, run, sdk, run_time):
        super().__init__(run, sdk, run_time, frozenset(), False, copy=False)

    def begin(self) -> None:
        pass

    def finish(self) -> None:
        pass


class _Group(_A):
    """`AnimationGroup`: its timings, its masks, its group suspended before its members begin and resumed after they
    finish."""

    def __init__(self, run, sdk, members: list, family: frozenset, suspend: bool, rate, lag: float,
                 run_time: float | None):
        rts = np.array([m.run_time for m in members], dtype=np.float64)
        self.starts = np.zeros(len(rts), dtype=np.float64)
        if len(rts) > 1:
            self.starts[1:] = np.add.accumulate(rts[:-1] * lag)
        self.ends = self.starts + rts
        self.max_end_time = float(max(self.ends, default=0.0))
        super().__init__(run, sdk, self.max_end_time if run_time is None else run_time, family, suspend, copy=False)
        self.members, self.rate = members, rate
        self.begun = np.zeros(len(members), dtype=bool)
        self.finished = np.zeros(len(members), dtype=bool)
        self.group_time = 0.0

    def begin(self) -> None:
        self.group_time = 0.0
        self.r.emit("begin", self.sdk)
        if self.suspend:
            self.r.suspend(self.sdk, self.family)
        for m in self.members:
            m.begin()

    def finish(self) -> None:
        for m in self.members:
            m.finish()
        self.begun[:] = True
        self.finished[:] = True
        self.r.emit("finish", self.sdk)
        if self.suspend:
            self.r.resume(self.sdk, self.family)

    def update_mobjects(self, dt: float) -> None:
        for k in np.nonzero(self.begun & ~self.finished)[0]:
            self.members[k].update_mobjects(dt)

    def interpolate(self, alpha: float) -> None:
        t = self.r.rate(self.rate, alpha, self.sdk) * self.max_end_time
        back = t < self.group_time
        new_begun = t >= self.starts
        new_finished = t > self.ends
        idx = np.nonzero((self.begun | new_begun) & (~self.finished | ~new_finished))[0]
        rts = self.ends[idx] - self.starts[idx]
        zero = rts == 0
        rts[zero] = 1
        subs = (t - self.starts[idx]) / rts
        if back:
            subs[(subs < 0) | zero] = 0
        else:
            subs[(subs > 1) | zero] = 1
        for k, s in zip(idx, subs, strict=True):
            self.members[k].interpolate(float(s))
        self.group_time = t
        self.begun = new_begun
        self.finished = new_finished


class _Succession(_Group):
    """`Succession`: no group of its own suspended; its first member begun at its begin, each next at the hand-off
    inside `interpolate`'s loop, and every member its clock never reached begun and finished by its finish."""

    def __init__(self, run, sdk, members, rate, lag, run_time):
        super().__init__(run, sdk, members, frozenset(), False, rate, lag, run_time)
        self.active = None
        self.index = 0
        self.active_start = self.active_end = None

    def _set_active(self, index: int) -> None:
        self.index = index
        if index >= len(self.members):
            self.active = self.active_start = self.active_end = None
            return
        self.active = self.members[index]
        self.active.begin()
        self.active_start = float(self.starts[index])
        self.active_end = float(self.ends[index])

    def _next(self) -> None:
        if self.active is not None:
            self.active.finish()
        self._set_active(self.index + 1)

    def begin(self) -> None:
        self.r.emit("begin", self.sdk)
        self._set_active(0)

    def finish(self) -> None:
        while self.active is not None:
            self._next()
        self.r.emit("finish", self.sdk)

    def update_mobjects(self, dt: float) -> None:
        if self.active is not None:
            self.active.update_mobjects(dt)

    def interpolate(self, alpha: float) -> None:
        cur = self.r.rate(self.rate, alpha, self.sdk) * self.max_end_time
        while self.active_end is not None and cur >= self.active_end:
            self._next()
        if self.active is not None and self.active_start is not None:
            rt = self.active.run_time
            self.active.interpolate((cur - self.active_start) / rt if rt != 0.0 else 1.0)


# -- the runner ---------------------------------------------------------------------------------------------------
class _Runner:
    def __init__(self, compiler):

        self.c = compiler
        self.flag: dict = {}
        self.events: list = []
        self.frame = 0
        self.seq = 0
        self.T = 1 / float(compiler.s.frame_rate)
        self.begun: dict = {}
        self.firsts: set = set()

    # the flag
    def emit(self, kind, item, nodes=frozenset(), changed=frozenset()) -> None:
        if kind == "begin" and item is not None:
            self.begun.setdefault(id(item), self.frame)
        self.events.append(Event(self.frame, self.seq, kind, item, frozenset(nodes), frozenset(changed)))
        self.seq += 1

    def suspend(self, item, family) -> None:
        changed = frozenset(n for n in family if not self.flag.get(n, False))
        for n in family:
            self.flag[n] = True
        self.emit("suspend", item, family, changed)

    def resume(self, item, family) -> None:
        changed = frozenset(n for n in family if self.flag.get(n, False))
        for n in family:
            self.flag[n] = False
        self.emit("resume", item, family, changed)

    def rate(self, fn, alpha, item) -> float:
        try:
            return float(fn(float(alpha)))
        except (TypeError, ValueError) as e:
            raise _Unknowable(f"{type(item).__name__}'s rate function does not give a number at progress "
                              f"{float(alpha)!r} ({e})") from e

    # times: `Compiler.solved_frame`'s (AD18 B3): the solve read at step 3's entry or, where step 3 read none, read
    # once now through the same entry (B9), and held by the end check either way (B3)
    def at(self, item, which: str) -> int:
        try:
            return self.c.solved_frame(item, which)
        except solve.WindowsRouteUnanswered as e:
            raise _Unknowable(str(e)) from e
        except ValueError as e:  # an item with no interval of its own
            raise _Unknowable(str(e)) from e

    # the release's animations from the SDK's items
    def family(self, handles, what: str) -> frozenset:
        from palladion.mobject.handle import family_nodes

        from .presence import _subtree

        out = set()
        for n in family_nodes(list(handles), what):
            out.update(id(m) for m in _subtree(n))
        return frozenset(out)

    def mobject_of(self, a) -> list:
        """The release's `mobject` of `a` as a member of a group: a group's own group, a structural group's none, a
        leaf's (`_grouped_mobjects`)."""
        a = played(a)
        if isinstance(a, (Sequential, Parallel)):
            return []
        if isinstance(a, AnimationGroup):
            if a.group is not None:
                return [a.group]
            return [m for x in a.animations if not _introduces(played(x)) for m in self.mobject_of(x)]
        return list(a._grouped_mobjects())

    def build(self, x, solved: bool):
        """The release's animation for the SDK item `x`. With `solved`, structural items and leaves take their solved
        lengths, and an item that starts after its place waits the difference first (the page's item 4)."""
        x = played(x)
        name = type(x).__name__
        if isinstance(x, Sequential):
            members = []
            prev_end = self.at(x, "start") if solved else None
            for c in x.items:
                c = played(c)
                if not isinstance(c, Animation | Sequential | Parallel):
                    continue
                m = self.build(c, solved)
                if solved:
                    gap = self.at(c, "start") - prev_end
                    if gap < 0:
                        raise _Unknowable(f"{type(c).__name__} starts before the item before it ends (solved frames)")
                    if gap > 0:
                        members.append(_Wait(self, None, gap * self.T))
                    prev_end = self.at(c, "end")
                members.append(m)
            from palladion.rate import linear

            return _Succession(self, x, members, linear, 1.0, None)
        if isinstance(x, Parallel):
            from palladion.rate import linear

            members = [self.delayed(c, x, solved) for c in x.items if isinstance(played(c), Animation | Sequential |
                                                                                  Parallel)]
            return _Group(self, x, members, frozenset(), False, linear, 0.0, None)
        if isinstance(x, AnimationGroup):  # composition groups: the release's own timings, always fixed
            members = [self.build(m, False) for m in x.animations]
            given = x.run_time if getattr(x, "_run_time_given", True) else None
            if isinstance(x, Succession):
                return _Succession(self, x, members, x.rate_func, float(x.lag_ratio),
                                   None if given is None else float(given))
            fam = self.family(self.mobject_of(x), name) if x.suspend_mobject_updating else frozenset()
            return _Group(self, x, members, fam, bool(x.suspend_mobject_updating), x.rate_func, float(x.lag_ratio),
                          None if given is None else float(given))
        if not isinstance(x, Animation):
            raise _Unknowable(f"{name} is not an animation the release plays")
        rt = (self.at(x, "end") - self.at(x, "start")) * self.T if solved else _release_run_time(x)
        if name == "Wait":
            return _Wait(self, x, rt)
        suspend = bool(getattr(x, "suspend_mobject_updating", True))
        # its object's family, which its starting copy copies whether or not its begin suspends it
        leaf = _A(self, x, rt, self.family(x._grouped_mobjects(), name), suspend)
        leaf.admitted = name in ADMITTED
        return leaf

    def delayed(self, c, parent, solved: bool):
        m = self.build(c, solved)
        if not solved:
            return m
        d = self.at(c, "start") - self.at(parent, "start")
        if d < 0:
            raise _Unknowable(f"{type(played(c)).__name__} starts before its Parallel (solved frames)")
        if d == 0:
            return m
        from palladion.rate import linear

        return _Succession(self, None, [_Wait(self, None, d * self.T), m], linear, 1.0, None)

    # one play
    def play(self, p, out: Run) -> None:
        p = played(p)
        solved = not _writable(p)
        s, e = self.at(p, "start"), self.at(p, "end")
        tops = ([self.delayed(c, p, solved) for c in p.items if isinstance(played(c), Animation | Sequential |
                                                                              Parallel)]
                if isinstance(p, Parallel) else [self.build(p, solved)])
        reach = _reach(tops)
        refused = [a for a in _leaves(tops) if isinstance(a, _A) and not isinstance(a, _Group | _Wait)
                   and not getattr(a, "admitted", True) and a.family]
        if refused:
            raise _PlayUnknown(reach, f"{type(refused[0].sdk).__name__}'s phases are not admitted: no recorded run "
                                      "of the pinned release pins what its begin and finish do (AD18 B7)")
        if not tops:
            return
        R = max(a.run_time for a in tops)
        if solved:
            n = e - s
            times = [j * self.T for j in range(n)]
        else:
            if R <= 0:
                raise _PlayUnknown(reach, f"{type(p).__name__}: a play of no run time, which the release refuses")
            times = list(np.arange(0, max(R, self.T), self.T))
            n = len(times)
            if n != e - s:
                raise _PlayUnknown(reach, f"{type(p).__name__} at {_line(p)}: the release draws {n} frames for a play "
                                          f"of {R!r} s and the solve gives it {e - s} (frames {s}–{e})")
        if n == 0:
            raise _PlayUnknown(reach, f"{type(p).__name__} at {_line(p)}: the solve gives this play no frame, and the "
                                      "release draws at least one")
        self.frame = s
        self.firsts.add(s)
        for a in tops:  # the begin pass (Scene.begin_animations)
            a.begin()
        for j, t in enumerate(times):  # play_internal's loop (update_to_time)
            self.frame = s + j
            for a in tops:
                a.update_mobjects(0.0)
                a.interpolate(float(t) / a.run_time if a.run_time else 1.0)
        self.frame = s + n
        for a in tops:  # the finish pass
            a.finish()


class _PlayUnknown(Exception):
    def __init__(self, reach: frozenset, reason: str):
        super().__init__(reason)
        self.reach, self.reason = reach, reason


def run(compiler) -> Run:
    """The compile's run, made once (`Compiler.release_run`)."""
    out = Run()
    if compiler._manim_clock():
        out.everything = Unknown("under Manim's frame clock (Scene(frame_clock=\"manim\")) the run is the frame-clock "
                                 "plan's part 2, not built yet")
        return out
    r = _Runner(compiler)
    kids, _ = compiler._root_children()
    for p in kids:
        if not isinstance(played(p), Animation | Sequential | Parallel):
            continue
        mark = len(r.events)
        saved, saved_begun, saved_firsts = dict(r.flag), dict(r.begun), set(r.firsts)
        try:
            r.play(p, out)
        except _PlayUnknown as e:
            del r.events[mark:]
            r.flag, r.begun, r.firsts = saved, saved_begun, saved_firsts
            for nid in e.reach:
                out.unknown.setdefault(nid, Unknown(e.reason))
        except _Unknowable as e:
            del r.events[mark:]
            r.flag, r.begun, r.firsts = saved, saved_begun, saved_firsts
            reach = _reach_of_item(r, p)
            for nid in reach:
                out.unknown.setdefault(nid, Unknown(e.reason))
    out.events = r.events
    out.begun = r.begun
    out.firsts = frozenset(r.firsts)
    return out


# -- helpers ------------------------------------------------------------------------------------------------------
def _introduces(a) -> bool:
    return bool(getattr(a, "introducer", False))


def _release_run_time(a) -> float:
    from .compile import _manim_run_time

    return _manim_run_time(a)


def _writable(item) -> bool:
    """Whether a Manim script can write the play: every item of fixed length, none anchored, no narration."""
    stack = [played(item)]
    while stack:
        x = played(stack.pop())
        if getattr(x, "_at", None) is not None or getattr(x, "_until", None) is not None:
            return False
        if isinstance(x, Sequential | Parallel):
            stack.extend(x.items)
            continue
        if not isinstance(x, Animation):
            return False
        if x.length[0] != "fixed":
            return False
        if isinstance(x, AnimationGroup):
            stack.extend(x.animations)
    return True


def _leaves(tops) -> list:
    out, stack = [], list(tops)
    while stack:
        a = stack.pop()
        out.append(a)
        stack.extend(getattr(a, "members", ()))
    return out


def _reach(tops) -> frozenset:
    out = set()
    for a in _leaves(tops):
        out |= a.family
    return frozenset(out)


def _reach_of_item(r: _Runner, p) -> frozenset:
    """Every node an animation of `p` could hold, from the SDK's own answer (a play the run could not build)."""
    out, stack = set(), [played(p)]
    from .presence import _subtree

    while stack:
        x = played(stack.pop())
        stack.extend(getattr(x, "items", ()))
        stack.extend(getattr(x, "animations", ()))
        if isinstance(x, Animation):
            try:
                handles = list(x._grouped_mobjects())
                if isinstance(x, AnimationGroup) and x.group is not None:
                    handles.append(x.group)
                out |= r.family(handles, type(x).__name__)
            except Exception:  # noqa: BLE001 - a family the SDK cannot name: nothing more to mark
                pass
            for n in x._suspends_nodes():
                out.update(id(m) for m in _subtree(n))
    return frozenset(out)


def _line(item) -> str:
    site = getattr(item, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


__all__ = ["ADMITTED", "Calls", "Event", "Parity", "Run", "Unknown", "calls", "run"]
