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

The run answers concretely only through what `ADMISSION` names (the page's item 5, as C3 ruled on read a17c742f,
2026-12-13): each name is backed by recorded runs of the pinned release or by `V10`'s grid, with the conditions under
which they back it (`_admit`). Everything else is `Unknown`, with its reason: an item, wrapper, composition or
condition the admission does not name, for every object its play reaches (`_operands`) over the whole scene; a play
whose solved frame count differs from the release's, the same; a play boundary the windows route does not prove, or
`frame_clock="manim"`, for every object; and for `release_calls`' calls on the object, where the scene-list model
stops or places an edge inside the release's play. A proven play's first frame stays a dt-0 frame for every object,
whether or not its animations are answered.

Not modelled here, and not part of the flag: the zero-step calls of a resume (each level calls its subtree again,
`AD18` §3.1 step 3) and the after-loop and wait-entry rounds (a play's first update is: its frame is in `firsts`),
how many copies an animation calls (a `Transform` calls three; the run records the frames), and the updaters' own
calls. An `.animate`'s copies are answered only where it is a play's own member beginning on a live object (the
shapes V10's grid pins): the release also calls the target it copied at construction, with the flags its object had
then, which the run does not model."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import NamedTuple

import numpy as np

from . import solve
from .animation import Animation, Parallel, Sequential, played
from .composition import AnimationGroup, Succession

# -- the admission (C3's ruling on read a17c742f, 2026-12-13) ------------------------------------------------------
# The run answers concretely only through what this table names, by exact class: a leaf, a group or a timeline
# structure it ports, each backed by recorded runs of the pinned release, and each with the conditions under which
# that backing holds (`_admit`). Anything else, a class not named, a subclass of one named, a wrapper (an item the
# compile plays through a stand-in), a named class outside its conditions, answers `Unknown` with its reason for
# everything the release could touch through it: every object of its play (its operands, the members of every group
# it sits in, by `_operands`), over the whole scene; where it puts a play boundary in doubt, every object. An entry
# is added only with the runs that back it; a shape a read finds the port wrong on is taken out, not ported.
#
# A pin (`.at`, `.until`) on an admitted item, and any play no Manim script can write, runs on its solved events (the
# page's item 4): `Wait`-led branches, backed by the suspension runs 9a and 9b and the release-spans runs
# `v5-pinned-dropped` and `trunk-hole`.
ADMISSION = {
    # leaves: (role, the runs that back it)
    "palladion.timeline.animation.Wait": ("leaf", "every suspension and release-spans run; V10's grid"),
    "palladion.animation.indication.Indicate": ("leaf", "V10's grid (L in every wrap, forms 1, 3, 7, 9, 9w), the "
                                                "exemption golden; the release-spans runs live-*, nested-*"),
    "palladion.animation.fading.FadeIn": ("leaf", "V10's grid (form 4) and exemption golden; release-spans "
                                          "fadein-group"),
    "palladion.animation.fading.FadeOut": ("leaf", "V10's exemption golden"),
    "palladion.mobject.animate.AnimationBuilder": ("leaf", "V10's grid (M in every wrap, form 2 on x, 9w), the "
                                                   "exemption golden's .animate; its copies only as a play's own "
                                                   "member beginning on a live object (read a17c742f, finding 1)"),
    # groups
    "palladion.timeline.composition.AnimationGroup": ("group", "the suspension runs (every holder), V10's grid (in a "
                                                      "group, H, forms 4, 7, 9, 9w); release-spans nested-*"),
    "palladion.timeline.composition.Succession": ("group", "the suspension runs 2, 3, 6, 8; V10's grid (Succession "
                                                  "first and last, forms 7, 9, 9w); release-spans succession-*"),
    "palladion.timeline.composition.LaggedStart": ("group", "V10's grid (form 1); the suspension run 4"),
    "palladion.timeline.composition.LaggedStartMap": ("group", "V10's grid (form 1, over VGroup(x, z))"),
    # timeline structure
    "palladion.timeline.animation.Sequential": ("structure", "the root's plays; a branch below a play: the "
                                                "suspension runs 3, 3b, 7, 8, 9"),
    "palladion.timeline.animation.Parallel": ("structure", "a play of several members: the suspension runs, V10's "
                                              "grid; a group below a play: the suspension run 7"),
}
# What an admitted leaf's flags must be, as each backing run has them: (introducer, remover, suspend_mobject_updating).
LEAF_FLAGS = {
    "palladion.animation.indication.Indicate": (False, False, True),
    "palladion.animation.fading.FadeIn": (True, False, True),
    "palladion.animation.fading.FadeOut": (False, True, True),
    "palladion.mobject.animate.AnimationBuilder": (False, False, True),
}


def _name(x) -> str:
    t = type(x)
    return f"{t.__module__}.{t.__qualname__}"


def _admit(x) -> str | None:
    """Why the run does not answer through the SDK item `x` as written (None: it does): `x` itself, not what it
    stands for (a wrapper is not admitted)."""
    from palladion.rate import linear

    what = type(x).__name__
    if played(x) is not x:
        return f"{what} is played through a stand-in (a wrapper), which no recorded run admits (AD18 B7)"
    entry = ADMISSION.get(_name(x))
    if entry is None:
        return (f"{what}'s phases are not admitted: no recorded run of the pinned release pins what its begin, "
                "finish and copies do (AD18 B7)")
    role = entry[0]
    if role == "structure":
        return None
    if role == "group":
        if x.rate_func is not linear:
            return f"{what} has a rate function other than linear, which no recorded run admits"
        if not isinstance(x.lag_ratio, int | float) or isinstance(x.lag_ratio, bool):
            return f"{what}'s lag_ratio is not a number"
        if not getattr(x, "suspend_mobject_updating", True):
            return f"{what} does not suspend its group, which no recorded run admits"
        if x.length[0] != "fixed" or not float(x.length[1]) > 0 or not float(x.max_end_time) > 0:
            return f"{what} runs for no time, whose clock no recorded run admits (read a17c742f, finding 6)"
        if any(m.length[0] != "fixed" or not float(m.length[1]) > 0 for m in x.animations):
            return f"{what} has a member that runs for no time, whose clock no recorded run admits"
        return None
    if role == "leaf":
        if _name(x) == "palladion.timeline.animation.Wait":
            if getattr(x, "frozen_frame", None) is not None:
                return "Wait(frozen_frame=...) is Manim's frame clock's alone"
            return None
        flags = (bool(getattr(x, "introducer", False)), bool(getattr(x, "remover", False)),
                 bool(getattr(x, "suspend_mobject_updating", True)))
        if flags != LEAF_FLAGS[_name(x)]:
            return (f"{what} with introducer, remover, suspend_mobject_updating = {flags}, which no recorded run "
                    "admits")
        if getattr(x, "_edits_family", False) or getattr(x, "_layout_calls", None):
            return f"{what} edits its object's family or pose in a container, which the run does not model"
        if x.length[0] == "fixed" and not float(x.length[1]) > 0:
            return f"{what} runs for no time, whose clock no recorded run admits (read a17c742f, finding 6)"
        return None
    return f"internal: {what} has an admission role {role!r}"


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
    setups: dict = field(default_factory=dict)  # id(item) -> the frame a Succession's hand-off began it
    plays: dict = field(default_factory=dict)  # id(root child) -> its (first frame, end frame), every proven play
    copies_unknown: dict = field(default_factory=dict)  # node id -> Unknown, for its copies' calls alone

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
        got = self.unknown.get(id(node)) or self.copies_unknown.get(id(node))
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
    """The frame of an `on_lists` edge where it is the release's: the root's begin at 0; a `Succession` member's
    set-up where the run's hand-off begins it; a begin or a clean-up of an item whose own first or end frame is its
    release play's (the run's begin pass or finish pass). Anywhere else `AD17`'s model places the edge inside the
    release's play (it splits a `Parallel` whose members end apart into plays of their own): the page's item 5's
    presence stop (read a17c742f, finding 2)."""
    item = played(edge.item)
    if edge.at == "setup":
        got = run.setups.get(id(item))
        if got is None:
            raise _Unknowable(f"the scene-list model sets {type(item).__name__} up where the run begins no Succession "
                              "member, so where the scene's list holds the object is not the release's")
        return got
    if item is played(compiler.root_item) and edge.at == "begin":
        return 0
    bounds = run.plays.get(id(played(edge.child)))
    if bounds is None:
        raise _Unknowable(f"the scene-list model's {edge.at} of {type(item).__name__} is in a play the run did not "
                          "prove")
    which = "start" if edge.at == "begin" else "end"
    f = _frame(compiler, run, item, which)
    if f != bounds[0 if which == "start" else 1]:
        raise _Unknowable(f"the scene-list model places {type(item).__name__}'s {edge.at} on frame {f}, inside its "
                          f"release play (frames {bounds[0]}–{bounds[1]}), whose begin and clean-up passes are at its "
                          "ends, so where the scene's list holds the object is not the release's")
    return f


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
            if _name(self.sdk) == "palladion.mobject.animate.AnimationBuilder":
                # `.animate` copied its target at construction, with the flags its object had then, and the release
                # calls that target beside the starting copy: the run answers its copies only in the shapes V10's grid
                # pins, a play's own member beginning on a live object (read a17c742f, finding 1; C3's counter-scene
                # `animate-target-hand-suspended`); elsewhere they are Unknown
                why = None
                if not getattr(self, "top", False):
                    why = "is not a play's own member, the only place recorded runs pin an .animate's copies"
                elif self.copy_live != self.family:
                    why = "begins while its object is suspended"
                if why is not None:
                    for n in self.family:
                        self.r.copies_unknown.setdefault(n, Unknown(
                            f"{type(self.sdk).__name__} at {_line(self.sdk)} {why}: the release also calls the target "
                            "it copied at construction, with the flags its object had then, which the run does not "
                            "model"))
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
        if index > 0 and self.active.sdk is not None:  # Succession.update_active_animation: set up, then begun
            self.r.setups.setdefault(id(self.active.sdk), self.r.frame)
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
        self.setups: dict = {}
        self.plays: dict = {}
        self.copies_unknown: dict = {}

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
        """The release's animation for the SDK item `x`, which the admission must name as written (`_admit`). With
        `solved`, structural items and leaves take their solved lengths, and an item that starts after its place waits
        the difference first (the page's item 4)."""
        why = _admit(x)
        if why is not None:
            raise _Unknowable(why)
        name = type(x).__name__
        if isinstance(x, Sequential):
            members = []
            prev_end = self.at(x, "start") if solved else None
            for c in x.items:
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

            return _Group(self, x, [self.delayed(c, x, solved) for c in x.items], frozenset(), False, linear, 0.0, None)
        if isinstance(x, AnimationGroup):  # composition groups: the release's own timings, always fixed
            members = [self.build(m, False) for m in x.animations]
            given = x.run_time if getattr(x, "_run_time_given", True) else None
            if isinstance(x, Succession):
                return _Succession(self, x, members, x.rate_func, float(x.lag_ratio),
                                   None if given is None else float(given))
            return _Group(self, x, members, self.family(self.mobject_of(x), name), True, x.rate_func,
                          float(x.lag_ratio), None if given is None else float(given))
        rt = (self.at(x, "end") - self.at(x, "start")) * self.T if solved else _release_run_time(x)
        if not rt > 0:
            raise _Unknowable(f"{name} runs for no time here, whose clock no recorded run admits (read a17c742f, "
                              "finding 6)")
        if name == "Wait":
            return _Wait(self, x, rt)
        # its object's family, which its starting copy copies; its begin suspends it (LEAF_FLAGS)
        return _A(self, x, rt, self.family(x._grouped_mobjects(), name), True)

    def delayed(self, c, parent, solved: bool):
        m = self.build(c, solved)
        if not solved:
            return m
        d = self.at(c, "start") - self.at(parent, "start")
        if d < 0:
            raise _Unknowable(f"{type(c).__name__} starts before its Parallel (solved frames)")
        if d == 0:
            return m
        from palladion.rate import linear

        return _Succession(self, None, [_Wait(self, None, d * self.T), m], linear, 1.0, None)

    # one play
    def play(self, p, s: int, e: int) -> None:
        solved = not _writable(p)
        tops = [self.delayed(c, p, solved) for c in p.items] if isinstance(p, Parallel) else [self.build(p, solved)]
        for a in tops:  # a play's own members (an .animate's copies are answered there alone)
            a.top = True
        if not tops:
            raise _Unknowable(f"{type(p).__name__} at {_line(p)}: a play of nothing, which the release refuses")
        R = max(a.run_time for a in tops)
        if solved:
            n = e - s
            times = [j * self.T for j in range(n)]
        else:
            if not R > 0:
                raise _Unknowable(f"{type(p).__name__}: a play of no run time, which the release refuses")
            times = list(np.arange(0, max(R, self.T), self.T))
            n = len(times)
            if n != e - s:
                raise _Unknowable(f"{type(p).__name__} at {_line(p)}: the release draws {n} frames for a play of "
                                  f"{R!r} s and the solve gives it {e - s} (frames {s}–{e})")
        if n == 0:
            raise _Unknowable(f"{type(p).__name__} at {_line(p)}: the solve gives this play no frame, and the release "
                              "draws at least one")
        self.frame = s
        for a in tops:  # the begin pass (Scene.begin_animations)
            a.begin()
        for j, t in enumerate(times):  # play_internal's loop (update_to_time)
            self.frame = s + j
            for a in tops:
                a.update_mobjects(0.0)
                a.interpolate(float(t) / a.run_time)
        self.frame = s + n
        for a in tops:  # the finish pass
            a.finish()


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
        p = played(p) if _admit(p) is None else p
        try:  # the play's boundaries: proven, or nothing after them is known for any object
            s, e = r.at(p, "start"), r.at(p, "end")
        except _Unknowable as err:
            out.everything = Unknown(f"a play's boundary is not proved ({err.reason}), so no frame of any object is "
                                     "known")
            return out
        r.plays[id(p)] = (s, e)
        r.firsts.add(s)  # a play's first frame steps every object by dt 0, whatever its animations (finding 3)
        mark = len(r.events)
        saved = dict(r.flag), dict(r.begun), dict(r.setups), dict(r.copies_unknown)
        try:
            r.play(p, s, e)
        except _Unknowable as err:
            del r.events[mark:]
            r.flag, r.begun, r.setups, r.copies_unknown = saved
            try:
                reach = _operands(r, p)
            except _Unknowable as why:
                out.everything = Unknown(f"{err.reason}; and the objects it could touch cannot be named ({why.reason})")
                return out
            for nid in reach:
                out.unknown.setdefault(nid, Unknown(err.reason))
    out.events = r.events
    out.begun = r.begun
    out.setups = r.setups
    out.plays = r.plays
    out.firsts = frozenset(r.firsts)
    out.copies_unknown = r.copies_unknown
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


def _operands(r: _Runner, item) -> frozenset:
    """Every node the release could touch through `item` (a play the run does not answer): the families of every
    object any item below it names, found by walking each item's own attributes (its subjects, targets, groups and
    other operands, a wrapper's inner items, what a closure-free attribute holds), so a class the run does not know
    reaches no fewer objects than it names (read a17c742f, finding 4). An object whose family cannot be named makes it
    raise `_Unknowable`."""
    from palladion.core import Node
    from palladion.mobject.handle import Mobject

    from .animation import Item
    from .presence import _subtree

    out: set = set()
    seen: set = set()
    stack = [item]
    while stack:
        v = stack.pop()
        if id(v) in seen:
            continue
        seen.add(id(v))
        if isinstance(v, Mobject):
            try:
                out |= r.family([v], "a play the run does not answer")
            except Exception as e:  # noqa: BLE001 - fail closed: an object whose family the SDK cannot name
                raise _Unknowable(f"{type(v).__name__}'s family cannot be named ({type(e).__name__})") from e
            for m in getattr(v, "submobjects", None) or ():
                stack.append(m)
            continue
        if isinstance(v, Node):
            out.update(id(m) for m in _subtree(v))
            continue
        if isinstance(v, Item):
            stack.append(played(v))
            stack.extend(vars(v).values())
            continue
        if isinstance(v, list | tuple | set | frozenset):
            stack.extend(v)
        elif isinstance(v, dict):
            stack.extend(v.keys())
            stack.extend(v.values())
    return frozenset(out)


def _line(item) -> str:
    site = getattr(item, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


__all__ = ["ADMISSION", "Calls", "Event", "LEAF_FLAGS", "Parity", "Run", "Unknown", "calls", "run"]
