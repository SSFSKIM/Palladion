"""The play's run, its event half (C3 `AD18` §3.1, pulled forward by the release-spans page).

The compile runs the pinned release's play loop once over the timeline's root children, each a play, and records what
the release does to each object's suspension flag and to the animations' starting copies: begins, finishes, suspends,
resumes, copies made and copies called. Its first output is `Compiler.release_spans` (the release-spans page,
`docs/doperpowers/plans/2026-12-13-p1-c3-v3-release-spans.md`): the frames on which the release's flag holds a node at
the scene's update pass. `Compiler.release_calls` joins the flag with where the scene's list holds the object
(`Compiler.on_lists`, `AD17`'s model) and with the copies' call frames; `Compiler.release_parity` sets the flag against
`suspension_spans`. Stage 1 of `AD18` adds the list half to the same run.

The control flow is a port of the release's methods, executed on concrete numbers (`AD18` B2): `Scene.begin_animations`,
`play_internal`'s loop and its finish pass, `Scene.update_to_time`; `Animation.begin`, `finish` and `update_mobjects`;
`suspend_updating` and `resume_updating`; `AnimationGroup`'s and `Succession`'s `begin`, `interpolate`, `finish`,
`update_mobjects` and `next_animation` (`manim/animation/composition.py`, CE 0.20.1), in float64 as the release
computes them. A play's frames are its solved frames: its begin pass at its first, frame j of its loop at its first
plus j, its finish pass at its end. A play that is a `Parallel` plays its items as top-level animations, any other is
one; below them a `Sequential` is a `Succession` and a `Parallel` an `AnimationGroup`, both structural.

The forms (the page's item 5; C3's consequence rule on read a17c742f, 2026-12-13). The run is a pinned skeleton that
answers the grid's forms: it answers concretely only for a scene whose every play is a composition `V10`'s release-
parity goldens exercise with rows equal to the release's on both spans and calls (`FORMS`, in `release_forms.py`,
derived from the grid by `test_release_spans_grid.py`), and only for an object standing where the grid's tracked object
x stood in an equal case. A play's form (`_Former`) names each item by its class object (`type(item) is cls`, never a
name), with the parameters that change what the release begins, suspends, copies or lists: a leaf's flags and
subjects, a group's `group=`, given run time, lag ratio and rate function, the members in order, and each object by
its place in the play, its shape (one node, or a group of nodes) and whether the scene's list holds it at the play's
begin. Lengths and the frame rate are not in it: the run does the release's float64 arithmetic on them, and a play
whose frame count is not the release's is caught by that arithmetic. The structure classes go through the same check
as the leaves and groups: the root must be a `Sequential` as authored, each of its items is one play as authored (a
nested `Sequential` is not flattened into plays), and a wrapper (an item the compile plays through a stand-in) is
refused as authored, before any stand-in. Anything else is `Unknown` for every object on the scene, with its reason:
a class, wrapper, pin, elastic length or form no golden exercises with equal rows; a play whose solved frame count
differs from the release's; a play boundary the windows route does not prove; `frame_clock="manim"`; and, object by
object, a place in a form where no equal case had x. `release_calls` is also `Unknown` for a handle with no node of its
own, and for its calls on the object where the scene-list model stops or places an edge inside the release's play.
A proven play's first frame is a dt-0 frame for every object.

Not modelled here, and not part of the flag: the zero-step calls of a resume (each level calls its subtree again,
`AD18` §3.1 step 3) and the after-loop and wait-entry rounds (a play's first update is: its frame is in `firsts`),
how many copies an animation calls (a `Transform` calls three; the run records the frames), and the updaters' own
calls. An `.animate`'s target, copied at construction with the flags its object had then, is called by the release
beside the starting copy; the run models the starting copy alone, so an `.animate`'s copies are answered only where
its form is one the grid holds equal (C3's counter-scene `animate-target-hand-suspended` in the record is why)."""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import NamedTuple

import numpy as np

from . import solve
from .animation import Parallel, Sequential, played
from .composition import AnimationGroup, Succession
from .release_forms import FORMS


# -- the forms ------------------------------------------------------------------------------------------------------
def _kinds() -> dict:
    """Each class a form can name, by class object: a subclass, an alias or a class of the same name is not one."""
    got = globals().get("_KINDS")
    if got is None:
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.indication import Indicate
        from palladion.mobject.animate import AnimationBuilder

        from .animation import Wait
        from .composition import LaggedStart, LaggedStartMap

        got = globals()["_KINDS"] = {
            Wait: "Wait", Indicate: "Indicate", FadeIn: "FadeIn", FadeOut: "FadeOut", AnimationBuilder: ".animate",
            AnimationGroup: "AnimationGroup", Succession: "Succession", LaggedStart: "LaggedStart",
            LaggedStartMap: "LaggedStartMap", Sequential: "Sequential", Parallel: "Parallel"}
    return got


class _Every:
    """The forms with no gate: every form, every place (for deriving `FORMS` from the grid)."""

    class _All:
        def __contains__(self, label) -> bool:
            return True

    def get(self, form, default=None):
        return ("", self._All())


EVERY_FORM = _Every()


def _letter(i: int) -> str:
    return "abcdefghijklmnopqrstuvwxyz"[i] if i < 26 else f"o{i}"


class _Former:
    """The forms of a scene's plays, in order: each play's form string and its places (node id -> the label of the
    object standing there). Raises `_Unknowable` naming the first item no form can hold."""

    def __init__(self, compiler, r):
        from palladion.mobject.handle import Mobject

        self.c, self.r, self.Mobject = compiler, r, Mobject
        s = compiler.s
        try:
            listed = r.family(list(s._handles), "the scene's list")
            handles = [h for h in [*s._handles, *s._timeline_handles()] if isinstance(h, Mobject)]
            self.inner = {n for h in handles if h.node is not None for n in r.family([h], "a handle") - {id(h.node)}}
        except Exception as e:  # noqa: BLE001 - fail closed: a family the SDK cannot name
            raise _Unknowable(f"the scene's objects' families cannot be named ({type(e).__name__}: {e})") from e
        self.state = dict.fromkeys(listed, "+")  # node id -> on the scene's list at the next play's begin: + - ?

    def plays(self) -> list:
        root = self.c.root_item
        if root is None:
            raise _Unknowable("the scene has no timeline, and every golden's is a Sequential of plays")
        self.refuse_as_authored(root)
        if type(root) is not Sequential:
            raise _Unknowable(f"the timeline's root is {type(root).__name__}, and every golden's is a Sequential of "
                              "plays")
        if self.c.s.narrations:
            raise _Unknowable("the scene has narration, which no golden exercises")
        out = []
        for p in root.items:
            self.labels, self.touched = {}, {}
            f = self.form(p)
            out.append((p, f, self.labels))
            for nid, how in self.touched.items():  # the list after the play, as its leaves leave it
                self.state[nid] = "?" if "out" in how and len(how) > 1 else "-" if "out" in how else "+"
        return out

    def refuse_as_authored(self, x) -> None:
        what = type(x).__name__
        if played(x) is not x:
            raise _Unknowable(f"{what} at {_line(x)} is a wrapper: the compile plays it through a stand-in "
                              f"({type(played(x)).__name__}), and no golden exercises a wrapper")
        if getattr(x, "_at", None) is not None or getattr(x, "_until", None) is not None:
            raise _Unknowable(f"{what} at {_line(x)} is pinned (.at or .until), and no golden exercises a pinned item")

    def form(self, x) -> str:
        from palladion.rate import linear

        what = type(x).__name__
        self.refuse_as_authored(x)
        kind = _kinds().get(type(x))
        if kind is None:
            raise _Unknowable(f"{what} at {_line(x)}: no golden exercises this class (a form names a class by the "
                              "class itself, not by its name)")
        if kind in ("Sequential", "Parallel"):
            return f"{kind}[" + ", ".join(self.form(c) for c in x.items) + "]"
        if x.length[0] != "fixed":
            raise _Unknowable(f"{what} at {_line(x)} has an elastic length, which no golden exercises")
        if not float(x.length[1]) > 0:
            raise _Unknowable(f"{what} at {_line(x)} runs for no time, which no golden exercises")
        if isinstance(x, AnimationGroup):
            lag = x.lag_ratio
            if not isinstance(lag, int | float) or isinstance(lag, bool):
                raise _Unknowable(f"{what} at {_line(x)}: its lag_ratio is not a number")
            group = "-" if x.group is None else self.obj(x.group, what, "on")
            given = "given" if getattr(x, "_run_time_given", True) else "own"
            rate = "linear" if x.rate_func is linear else f"rate {getattr(x.rate_func, '__qualname__', '?')}"
            held = "" if getattr(x, "suspend_mobject_updating", True) else ", unsuspended"
            members = ", ".join(self.form(m) for m in x.animations)
            return f"{kind}(group {group}, run_time {given}, lag_ratio {float(lag)!r}, {rate}{held})[{members}]"
        if kind == "Wait":
            if getattr(x, "frozen_frame", None) is not None:
                raise _Unknowable(f"Wait(frozen_frame=...) at {_line(x)} is Manim's frame clock's alone")
            return "Wait"
        intro, remove = bool(getattr(x, "introducer", False)), bool(getattr(x, "remover", False))
        flags = ("i" if intro else "") + ("r" if remove else "") + \
            ("s" if getattr(x, "suspend_mobject_updating", True) else "")
        if getattr(x, "_edits_family", False) or getattr(x, "_layout_calls", None):
            flags += ", edits its family"
        how = "out" if remove else "in" if intro else "on"
        subjects = ", ".join(self.obj(h, what, how) for h in x._grouped_mobjects())
        return f"{kind}({subjects} | {flags})"

    def obj(self, h, what: str, how: str) -> str:
        """An object's token: a group of nodes as `G(...)` of its members; a node as its label in the play, `+` `-`
        or `?` (on the scene's list at the play's begin), and `^n` where its family is not the node alone or the node
        sits in another handle's family."""
        if not isinstance(h, self.Mobject):
            raise _Unknowable(f"{what} holds {type(h).__name__}, which is not a mobject")
        if h.node is None:
            return "G(" + ", ".join(self.obj(m, what, how) for m in (getattr(h, "submobjects", None) or ())) + ")"
        try:
            fam = self.r.family([h], what)
        except Exception as e:  # noqa: BLE001 - fail closed: a family the SDK cannot name
            raise _Unknowable(f"{type(h).__name__}'s family cannot be named ({type(e).__name__})") from e
        nid = id(h.node)
        label = self.labels.get(nid)
        if label is None:
            label = _letter(len({v for v in self.labels.values()}))
        for n in fam:
            self.labels.setdefault(n, label)
            self.touched.setdefault(n, set()).add(how)
        odd = "" if len(fam) == 1 and nid not in self.inner else f"^{len(fam)}"
        return f"{label}{self.state.get(nid, '-')}{odd}"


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
    unknown: dict = field(default_factory=dict)  # node id -> Unknown, where no equal case had x at its place
    everything: Unknown | None = None  # an Unknown for every node (the scene outside the forms, Manim's clock, ...)
    firsts: frozenset = frozenset()  # each play's first frame, where the release's every call has dt 0
    begun: dict = field(default_factory=dict)  # id(item) -> the frame of its first begin
    setups: dict = field(default_factory=dict)  # id(item) -> the frame a Succession's hand-off began it
    plays: dict = field(default_factory=dict)  # id(root child) -> its (first frame, end frame), every proven play
    forms: list = field(default_factory=list)  # each play's (form, {node id: its label}), as `_Former` gives them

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
    if node is None:
        why = Unknown(f"{type(handle).__name__} has no node of its own: the release calls a group's own updaters "
                      "beside its members', which the run does not follow (ask for a member)")
        return Calls(why, why, run.firsts)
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
        if isinstance(a, (Sequential, Parallel)):
            return []
        if isinstance(a, AnimationGroup):
            if a.group is not None:
                return [a.group]
            return [m for x in a.animations if not _introduces(x) for m in self.mobject_of(x)]
        return list(a._grouped_mobjects())

    def build(self, x):
        """The release's animation for the SDK item `x`, as authored (its form is one `FORMS` holds)."""
        from palladion.rate import linear

        name = type(x).__name__
        if isinstance(x, Sequential):
            return _Succession(self, x, [self.build(c) for c in x.items], linear, 1.0, None)
        if isinstance(x, Parallel):
            return _Group(self, x, [self.build(c) for c in x.items], frozenset(), False, linear, 0.0, None)
        if isinstance(x, AnimationGroup):  # composition groups: the release's own timings
            members = [self.build(m) for m in x.animations]
            given = x.run_time if getattr(x, "_run_time_given", True) else None
            if isinstance(x, Succession):
                return _Succession(self, x, members, x.rate_func, float(x.lag_ratio),
                                   None if given is None else float(given))
            return _Group(self, x, members, self.family(self.mobject_of(x), name), True, x.rate_func,
                          float(x.lag_ratio), None if given is None else float(given))
        rt = _release_run_time(x)
        if name == "Wait":
            return _Wait(self, x, rt)
        # its object's family, which its starting copy copies; its begin suspends it
        return _A(self, x, rt, self.family(x._grouped_mobjects(), name), bool(getattr(x, "suspend_mobject_updating",
                                                                                      True)))

    # one play
    def play(self, p, s: int, e: int) -> None:
        tops = [self.build(c) for c in p.items] if isinstance(p, Parallel) else [self.build(p)]
        if not tops:
            raise _Unknowable(f"{type(p).__name__} at {_line(p)}: a play of nothing, which the release refuses")
        R = max(a.run_time for a in tops)
        if not R > 0:
            raise _Unknowable(f"{type(p).__name__} at {_line(p)}: a play of no run time, which the release refuses")
        times = list(np.arange(0, max(R, self.T), self.T))
        n = len(times)
        if n != e - s:
            raise _Unknowable(f"{type(p).__name__} at {_line(p)}: the release draws {n} frames for a play of {R!r} s "
                              f"and the solve gives it {e - s} (frames {s}–{e})")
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
    hand = _by_hand(compiler)
    if hand is not None:
        out.everything = Unknown(hand)
        return out
    r = _Runner(compiler)
    try:
        plays = _Former(compiler, r).plays()
    except _Unknowable as err:
        out.everything = Unknown(f"the scene is outside the forms: {err.reason}")
        return out
    out.forms = [(f, labels) for _, f, labels in plays]
    unknown: dict = {}
    for i, (p, f, labels) in enumerate(plays):
        backed = FORMS.get(f)
        if backed is None:
            out.everything = Unknown(f"the scene is outside the forms: play {i + 1} ({type(p).__name__} at "
                                     f"{_line(p)}) is {f}, which no golden exercises with rows equal to the "
                                     "release's on both spans and calls")
            return out
        for nid, label in labels.items():
            if label not in backed[1]:
                unknown.setdefault(nid, Unknown(f"in play {i + 1} ({f}) the object stands at {label}, where no "
                                                "golden case equal to the release has its tracked object"))
    for p, _, _ in plays:
        try:
            s, e = r.at(p, "start"), r.at(p, "end")
        except _Unknowable as err:
            out.everything = Unknown(f"a play's boundary is not proved ({err.reason}), so no frame of any object is "
                                     "known")
            return out
        r.plays[id(p)] = (s, e)
        r.firsts.add(s)  # a play's first frame steps every object by dt 0, whatever its animations
        try:
            r.play(p, s, e)
        except _Unknowable as err:
            out.everything = Unknown(err.reason)
            return out
    out.events, out.begun, out.setups, out.plays = r.events, r.begun, r.setups, r.plays
    out.firsts = frozenset(r.firsts)
    out.unknown = unknown
    return out


# -- helpers ------------------------------------------------------------------------------------------------------
def _by_hand(compiler) -> str | None:
    """Why no frame is known where an object's updating is suspended or resumed by hand at the scene's start
    (`Mobject.suspend_updating`, `resume_updating`): the run starts every flag clear and plays only the animations'
    suspensions, where the release starts from the hand's state (and a resume calls the updaters there); else None."""
    from palladion.animation import updaters

    for h in compiler._declaring_handles():
        for e in updaters._events(h):
            if e.kind in ("suspend", "resume"):
                done = "suspended" if e.kind == "suspend" else "resumed"
                return (f"{h!r}'s updating is {done} by hand ({e.kind}_updating at {updaters._where(e.site)}), "
                        "which the run does not play, so no frame of any object is known")
    return None


def _introduces(a) -> bool:
    return bool(getattr(a, "introducer", False))


def _release_run_time(a) -> float:
    from .compile import _manim_run_time

    return _manim_run_time(a)


def _line(item) -> str:
    site = getattr(item, "site", None)
    return f"{site[0]}:{site[1]}" if site is not None and site[1] > 0 else "an unknown line"


__all__ = ["EVERY_FORM", "FORMS", "Calls", "Event", "Parity", "Run", "Unknown", "calls", "run"]
