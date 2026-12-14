"""The Python stepped bake, its first stage (C3 AD13; the amendment of 2026-12-12, section (a);
V5's M1 page, section 1a's stage 1): the updaters the tracer cannot follow, run in Python on
the author's own objects once per call Manim makes, and played back from what they wrote.

**Which scenes bake.** A scene is a bake scene when an updater does not trace (the admission
refuses it, any clause but 2, whose carrier has no node to write) or when it holds a `Do` and
an updater (the stage page's section 1, item 1: found at the compile, before any probe). A
bake scene runs *every* updater the schedule calls in the bake, in Manim's update order, so no
traced updater ever runs beside a baked call or a `Do`. On the default clock an updater is
called only while its object is on Manim's scene lists (`_cuts`); under `frame_clock="manim"`
the calls are the producer's (`calls`), which keeps the lists itself.

**Two compiles, never one.** A bake runs the author's code on the author's objects, so the
package is built by a compile that reads none of the Python state the bake touched (root
`I2`'s (6b)). `record(scene)` compiles the scene with its bakes run (the loop), and returns
their samples without building a package; `provide(scene, samples)` hands them to the next
compile of that scene, which plays them back and runs no step. A compile of a bake scene
with neither refuses (`BAKE_NEEDS_RUNNER`). Samples are read once: the compile that plays
them takes them, and a later compile finds none.

**The loop** (`_Loop`) iterates the scene's frames ascending and, at each, the schedule's calls
(`Schedule.frame_calls`) in their order, a handle's consecutive calls as one call of its
updaters in Manim's list order (the handle's call is the unit), and each `Do` at its solved
instant, between the calls before a boundary's body and those after. A call's argument is
the handle itself, as Manim's is (`_redirecting`): the author's own state on it is the
handle's, and its methods run on running views (`running`), head 1's views of the handle,
whose reads are the read source's numbers (`Builder`). What a call writes is taken from the
views' recorded edits as numbers and becomes the property's working value, which every later
read takes until a clip other than the bake writes the property (`_Working`).

**Playback** (M1's page, section 4, `V1`'s exact table): each baked property is one step clip
over the union of the windows of the runs that write it, whose step reads its table of
samples with one `Sampled` node per component at j = floor(elapsed / dt + 0.5), the table
padded to 2^m + 1 samples over [0, 2^m] so that an integer j reads sample j bit for bit; its
first sample is an instant at the clip's start, so the first frame shows it. Every −0.0 is
written as +0.0.

**The interim form of the hand-over:** the registry here (`provide`) passes samples within
one process, keyed weakly by the scene object. The runner's two builder runs, which pass them
between two processes, replace it."""

from __future__ import annotations

import contextlib
import dataclasses
import hashlib
import math
import os
import random
import sys
import threading
import types
import weakref
from dataclasses import dataclass, field

import numpy as np

from . import running
from .schedule import BODY_RESUME, CALL_UPDATER
from .updaters import UpdaterRefused, _where, made_at_the_line, pending_calls
from .updaters import _updater_name as _named

# -- the samples and their hand-over -------------------------------------------------------


@dataclass(frozen=True)
class Track:
    """One baked property's samples: `node`, the node's index among the scene's nodes (the
    trees the compile writes, in order, each in preorder: `_node_index`); `prop`; `start` and
    `end`, the indices in `Schedule.runs()` of the runs whose start and end points anchor its
    clip; `place`, its order in a frame (`Schedule.place`); `frames`, its solved first and last
    frame; `values`, its value at each frame from the first to the last."""

    node: int
    prop: str
    start: int
    end: int
    place: int
    frames: tuple
    values: tuple
    site: tuple | None = None


@dataclass(frozen=True)
class Samples:
    """What one scene's bakes wrote (`record`), for the compile that plays it (`provide`)."""

    tracks: tuple


# scene -> its samples, until the compile that plays them takes them (the interim hand-over)
_SAMPLES: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_RECORDING = threading.local()  # .scene: the scene `record` compiles, whose bakes run
_FORCED = threading.local()  # .scenes: scenes a test makes bake scenes whatever traces (`forced`)


class _Recorded(BaseException):
    """Carries a recorded scene's samples out of its compile, which builds no package."""

    def __init__(self, samples: Samples):
        super().__init__("internal: a bake's samples leaving the compile that recorded them")
        self.samples = samples


def record(scene) -> Samples:
    """Compiles `scene`, running its bakes in this process, and returns what they wrote; the
    compile builds no package and changes nothing it does not roll back. The first builder
    run's core, and the tests' loop."""
    _RECORDING.scene = scene
    try:
        scene.to_wire()
    except _Recorded as r:
        return r.samples
    finally:
        _RECORDING.scene = None
    raise UpdaterRefused(f"the scene {_stem(scene)} has no Python stepped bake: every updater traces, or it has none")


def provide(scene, samples: Samples) -> None:
    """Hands `samples` (`record`'s) to the next compile of `scene`, which plays them back."""
    if not isinstance(samples, Samples):
        raise TypeError(f"provide() takes the Samples record() gives, not {type(samples).__name__}")
    _SAMPLES[scene] = samples


@contextlib.contextmanager
def forced(scene):
    """For tests: `scene` is a bake scene whatever its updaters trace (the parity of a traced
    updater and the same one baked, M1's acceptance 2)."""
    scenes = getattr(_FORCED, "scenes", None)
    if scenes is None:
        scenes = _FORCED.scenes = weakref.WeakSet()
    scenes.add(scene)
    try:
        yield
    finally:
        scenes.discard(scene)


_WITHHELD = threading.local()  # .depth: inside `_withheld`, for tests only


@contextlib.contextmanager
def _withheld():
    """For tests of the admission: no scene bakes, so an updater the admission refuses is
    refused as it was before the bake (its verdict, which in a bake scene decides what the
    bake takes); a `Do` beside an updater then runs nothing."""
    _WITHHELD.depth = getattr(_WITHHELD, "depth", 0) + 1
    try:
        yield
    finally:
        _WITHHELD.depth -= 1


def _is_withheld() -> bool:
    return getattr(_WITHHELD, "depth", 0) > 0


def _stem(scene) -> str:
    return getattr(scene, "name", None) or type(scene).__name__


# -- determinism ----------------------------------------------------------------------------

def seed_generators(key: str) -> None:
    """Seeds the global generators (`random`, `numpy.random`) from a scene's key, as a builder
    run does before the script's first line: an author's own seeding then stands, and an
    unseeded script draws the same in every run."""
    seed = int.from_bytes(hashlib.sha256(key.encode("utf-8")).digest()[:4], "little")
    random.seed(seed)
    np.random.seed(seed)


# The generators a step may make, by what is called: each draws from the operating system's
# entropy when made with no seed (or None). Each takes its seed as its one argument (by
# position or by keyword), so the call's first argument is the seed wherever one is given.
_SEEDED_BY = {random.Random: "random.Random", random.seed: "random.seed",
              np.random.default_rng: "numpy.random.default_rng", np.random.RandomState: "numpy.random.RandomState",
              np.random.seed: "numpy.random.seed", np.random.SeedSequence: "numpy.random.SeedSequence"}
_BIT_GENERATORS = tuple(c for c in (getattr(np.random, n, None) for n in ("PCG64", "PCG64DXSM", "MT19937", "Philox",
                                                                          "SFC64")) if c is not None)
_SEED_NAMES = ("seed", "x", "a", "entropy")
_KEYED = tuple(c for c in (getattr(np.random, "Philox", None),) if c is not None)  # seeded by a seed or a key
_ALWAYS_ENTROPY = {random.SystemRandom: "random.SystemRandom"}  # its draws are the system's, seeded or not


def _generator_made(callee, first, shape):
    """`(name, seeded)` for a call of `callee` that makes a generator, where `first` is the
    call's first argument and `shape()` gives its `(positional count, keyword names)`
    (`_call_shape`; None where it spreads them with `*` or `**`): `seeded` True where the
    seed it takes is seen and not None, False where it takes none or None, None where it is
    not seen. A `functools.partial` is read as the call it makes: its bound arguments first,
    then the call's, a keyword of the call over one the partial binds. None for any other
    call, whose shape is not asked."""
    import functools

    args, kw = (), {}
    while isinstance(callee, functools.partial):
        args, kw = callee.args + args, {**callee.keywords, **kw}
        callee = callee.func
    try:
        name = _SEEDED_BY.get(callee)
        always = _ALWAYS_ENTROPY.get(callee)
    except TypeError:  # not hashable: not one of these
        return None
    if always is not None:
        return always, False
    if name is None and isinstance(callee, type) and callee in _BIT_GENERATORS:
        name = f"numpy.random.{callee.__name__}"
    if name is None:
        return None
    if args:  # bound by position: no argument of the call takes its place
        return name, args[0] is not None
    got = shape()
    if got is None:  # the call's arguments are spread: its seed, if it passes one, is not seen
        return name, None
    npos, names = got
    seeds = _SEED_NAMES + (("key",) if callee in _KEYED else ())  # Philox: a key seeds it as a seed does
    known, unseen = {}, False  # the seed arguments whose values are seen, and whether one is not
    if npos > 0:  # the call's first argument, by position, is the seed; a key after it is not seen
        known["seed"] = first
        unseen = callee in _KEYED and (npos > 1 or "key" in names)
    else:
        for j, k in enumerate(names):
            if k in seeds:
                if j == 0:
                    known[k] = first
                else:
                    unseen = True
                    known.pop(k, None)
    for k in seeds:  # the partial's, where the call does not give its own
        if k in kw and k not in names and not (npos > 0 and k in _SEED_NAMES):
            known[k] = kw[k]
    if any(v is not None for v in known.values()):
        return name, True
    return name, None if unseen else False


_SHAPES: dict = {}  # (code, offset) -> its call's shape (`_call_shape`)


def _call_shape(code, offset: int):
    """`(positional count, keyword names)` of the call at `offset` of `code`, as its bytecode
    passes them; None for a call that spreads them (`f(*a, **k)`)."""
    key = (code, offset)
    if key in _SHAPES:
        return _SHAPES[key]
    import dis

    out, prev = None, None
    for ins in dis.get_instructions(code):
        if ins.offset == offset:
            if ins.opname == "CALL":  # 3.12: a KW_NAMES just before it names the keywords
                names = tuple(prev.argval) if prev is not None and prev.opname == "KW_NAMES" else ()
                out = (ins.arg - len(names), names)
            elif ins.opname == "CALL_KW" and prev is not None and isinstance(prev.argval, tuple):  # 3.13
                out = (ins.arg - len(prev.argval), tuple(prev.argval))
            break
        prev = ins
    _SHAPES[key] = out
    return out


@contextlib.contextmanager
def _watching(who):
    """Refuses a generator made with no seed, or with a seed that is None, while a baked
    step runs (`BAKE_UNSEEDED_GENERATOR`), at the author's line, a `functools.partial` read
    as the call it makes."""
    mon = sys.monitoring
    tool = next((i for i in (5, 4, 3, 2, 1, 0) if mon.get_tool(i) is None), None)
    if tool is None:
        held = ", ".join(sorted({str(mon.get_tool(i)) for i in range(6)}))
        raise RuntimeError(f"the bake watches a step's calls for unseeded generators through sys.monitoring, and all "
                           f"six of its tool ids are held by other tools ({held}). Run the build without them.")
    thread = threading.get_ident()

    def on_call(code, offset, callee, first):
        if threading.get_ident() != thread:
            return None
        if callee is type and first is not mon.MISSING and type(first) in _ORIGINAL and _author_code(code):
            _refuse_type(who, first, sys._getframe(1))
        got = _generator_made(callee, first, lambda: _call_shape(code, offset))
        if got is None or got[1]:
            return None
        name = got[0]
        frame = sys._getframe(1)
        while frame is not None and not _author_frame(frame):
            frame = frame.f_back
        site = (frame.f_code.co_filename, frame.f_lineno) if frame is not None else ("<unknown>", 0)
        if got[1] is None:
            raise _diagnostic("BAKE_UNSEEDED_GENERATOR",
                              f"{who()} at {_where(site)} makes a {name} while it steps, and the build does not "
                              "see from its arguments whether it gives a seed (they are spread with * or **, or the "
                              "seed follows another argument); one made with none draws from the operating "
                              "system's entropy, which the build cannot repeat.", site)
        raise _diagnostic("BAKE_UNSEEDED_GENERATOR",
                          f"{who()} at {_where(site)} makes a {name} with no seed while it steps; its draws come "
                          "from the operating system's entropy, so the build cannot repeat them.", site)

    mon.use_tool_id(tool, "palladion: unseeded generators in a baked step")
    try:
        mon.register_callback(tool, mon.events.CALL, on_call)
        mon.set_events(tool, mon.events.CALL)
        yield
    finally:
        mon.set_events(tool, 0)
        mon.register_callback(tool, mon.events.CALL, None)
        mon.free_tool_id(tool)


def _author_code(code) -> bool:
    from .updaters import _author_file

    return _author_file(code.co_filename)


def _refuse_type(who, real, frame) -> None:
    """`type(m)` in the author's code of a handle the bake stands in for while it steps: its
    class there is a subclass of the author's, so `type(m) is C` would not hold. Refused by
    name, with the comparison that holds."""
    while frame is not None and not _author_frame(frame):
        frame = frame.f_back
    site = (frame.f_code.co_filename, frame.f_lineno) if frame is not None else None
    cls = _ORIGINAL[type(real)]
    raise UpdaterRefused(f"{who()} at {_where(site) if site else 'an unknown line'} asks type() of {real!r} while it "
                         f"steps, where a bake stands a subclass of {cls.__name__} in for its class, so type() is not "
                         f"{cls.__name__} there. Compare with isinstance(..., {cls.__name__}).")


def _author_frame(frame) -> bool:
    from .updaters import _author_file

    return _author_file(frame.f_code.co_filename)


def _diagnostic(code: str, message: str, site=None):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = site if site is not None else (None, None)
    return DiagnosticError(code, message, file, line)


def _author_site():
    frame = sys._getframe(1)
    while frame is not None and not _author_frame(frame):
        frame = frame.f_back
    return (frame.f_code.co_filename, frame.f_lineno) if frame is not None else None


# -- which scenes bake, and the compile's two hooks -------------------------------------------

@dataclass
class _Plan:
    """A bake scene's state from the plan phase to the emit phase."""

    sched: object
    runs: list
    dos: list
    handles: list
    samples: Samples | None
    recording: bool
    cause: object = None
    nodes: dict = field(default_factory=dict)  # id(node) -> its index (`_node_index`)
    by_index: list = field(default_factory=list)
    # on the default clock, each run's window cut to Manim's scene lists (`_cuts`): its start
    # and end points, or None where its object is on no list over it; None under Manim's clock
    cuts: list | None = None


_PLANS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()  # compiler -> _Plan


def plan(compiler, handles, cause=None) -> bool:
    """The plan phase for a bake scene: True where the scene bakes (a `Do` beside an updater,
    `cause` an updater the admission refused, or a test's `forced`), after which the tracer
    plans nothing. A `Do` in a scene with no updater is refused here."""
    from .do import Do
    from .updaters import _UpdaterItem

    _PLANS.pop(compiler, None)
    dos = [it for it in compiler.items if isinstance(it, Do)]
    items = [it for it in compiler.items if isinstance(it, _UpdaterItem)]
    has_updater = _attached(handles, items)
    if dos and not has_updater:
        d = dos[0]
        raise UpdaterRefused(f"{d._text()} at {_where(d.site)} changes nothing any updater of this scene reads at "
                             "build, since the scene has none. Write the change as the scene's state before the "
                             "timeline.")
    if _is_withheld():
        return False
    forced_ = compiler.s in getattr(_FORCED, "scenes", ())
    if cause is None and not dos and not forced_:
        return False
    if not has_updater:
        return False
    if compiler.frame_clock != "manim":  # its refusal holds in a bake scene too, before either entry
        from .updaters import _refuse_call_updater

        _refuse_call_updater(items)
    _begin(compiler, handles, items, dos, cause)
    return True


def _attached(handles, items) -> bool:
    """Whether an updater is attached anywhere in the scene: an `AddUpdater` item, or a
    handle whose calls before the timeline leave one attached (its additions, removals and
    clears replayed in order; a suspension or an item that only suspends attaches nothing)."""
    from .updaters import _events

    if any(it.kind == "add" for it in items):
        return True
    seen: set = set()
    for h in handles:
        for x in h.get_family():
            if id(x) in seen:
                continue
            seen.add(id(x))
            fns: list = []
            for e in _events(x):
                if e.item:
                    continue
                if e.kind == "add":
                    fns.append(e.fn)
                elif e.kind == "remove":
                    fns = [f for f in fns if not f == e.fn]
                elif e.kind == "clear":
                    fns = []
            if fns:
                return True
    return False


def takes(compiler, handles, error) -> bool:
    """Whether the admission's refusal `error` makes the scene a bake scene (cause (a)): any
    updater that does not trace, but one whose carrier has no node on a tree the compile writes
    (clause 2), and a read of V3's that is not built (`WaitsForV3`)."""
    from palladion.ir.diagnostics import DiagnosticError

    from .updaters import Inadmissible, WaitsForV3

    if isinstance(error, WaitsForV3) or isinstance(error, Inadmissible) and error.clause == 2:
        return False
    if not isinstance(error, (UpdaterRefused, DiagnosticError)):  # the trace's and the admission's refusals
        return False  # alone: anything else is not a verdict on the updater, and stands
    return plan(compiler, handles, cause=error)


def _begin(compiler, handles, items, dos, cause) -> None:
    from .schedule import Schedule, _placed

    manim = compiler.frame_clock == "manim"
    if manim and dos:  # its place among the frame's calls is not read under that clock yet
        d = dos[0]
        raise UpdaterRefused(f"{d._text()} at {_where(d.site)} runs in a scene on Manim's frame clock "
                             "(Scene(frame_clock=\"manim\")), where this build does not yet place a Do among a "
                             "frame's updater calls. Build the scene on the default clock.")
    sched = Schedule(compiler, items, handles)
    for d in dos:
        _placed(sched.clock, d)
    runs = list(sched.produce(handles))
    _refuse_blocked(compiler, sched, runs, handles, items)
    cuts = None if manim else _cuts(sched, runs)
    if manim:
        _refuse_unkeyed(sched, items)
    scene = compiler.s
    recording = getattr(_RECORDING, "scene", None) is scene
    samples = None if recording else _SAMPLES.pop(scene, None)
    if not recording and samples is None:
        raise _diagnostic("BAKE_NEEDS_RUNNER", f"the scene {_stem(scene)} has a Python stepped bake ({_why(cause, dos)}), "
                          "which needs two builder runs, and this compile was given no samples.")
    if not manim:  # the solver's frames, whatever the order route; never a windows answer (none is read
        compiler.require_solve()  # under Manim's clock, whose frames are its arithmetic: `_frames`)
    p = _Plan(sched, runs, dos, list(handles), samples, recording, cause, cuts=cuts)
    p.nodes, p.by_index = _node_index(compiler, handles)
    _PLANS[compiler] = p
    if samples is not None:
        from .updaters import _declare_stepped

        for t in samples.tracks:
            if not 0 <= t.node < len(p.by_index):
                raise RuntimeError(f"internal: a bake's track names node {t.node}, and this compile has "
                                   f"{len(p.by_index)}")
            _declare_stepped(compiler, p.by_index[t.node], t.prop)


def _refuse_blocked(compiler, sched, runs, handles, items) -> None:
    """Manim's `Mobject.update` returns at an object whose own updating is suspended, before it
    reaches its members: an updater under an ancestor suspended alone is never called there.
    Before the timeline, head 1's refusal (`updaters._refuse_blocked`), on either clock; on
    the timeline, a `SuspendUpdating(..., recursive=False)` of an ancestor of a handle whose
    updaters run after it, refused by name: the bake would call them."""
    from .schedule import _Pt, _segments
    from .updaters import _refuse_blocked as blocked

    seen: set = set()
    for run in runs:
        h = run.handle
        if id(h) in seen:
            continue
        seen.add(id(h))
        blocked(h, handles, _segments(compiler, sched.clock, h, sched.timed[id(h)])[1])
    for it in items:
        if it.kind != "suspend" or it.recursive:
            continue
        at = _Pt(it, "start")
        for run in runs:
            h = run.handle
            if h is it.mobject or not any(m is h for m in it.mobject.get_family()):
                continue
            if sched.clock.le(run.end, at) and not sched.clock.same(run.end, at):
                continue  # its updaters stop before the suspension
            fn = run.entries[0][1]
            raise UpdaterRefused(
                f"{it._text()} at {_where(it.site)} suspends {it.mobject!r}'s own updating alone, and {h!r} under it "
                f"has an updater ({_updater_name(fn)}) that runs after it: Manim's update of {it.mobject!r} returns "
                f"before it reaches {h!r} while {it.mobject!r} stays suspended, so Manim does not call "
                f"{_updater_name(fn)} there, and this build would.")
    _refuse_under_suspended(compiler, sched, runs, handles, items)


def _refuse_under_suspended(compiler, sched, runs, handles, items) -> None:
    """However an ancestor's suspension began (its own call or item, recursive or not, or an
    ancestor's of its own), a run of a member's updaters over a span where the ancestor's own
    updating stays suspended is refused by name: Manim's update of the ancestor returns there
    before it reaches the member, whatever the member's own state (a member resumed alone)."""
    from .schedule import END, _timed

    clock = sched.clock
    manim = compiler.frame_clock == "manim"

    def before(a, b):
        return clock.le(a, b) and not clock.same(a, b)

    tops, ids = [], set()
    for x in [*handles, *(it.mobject for it in items if it.kind in ("suspend", "resume"))]:
        if id(x) not in ids:
            ids.add(id(x))
            tops.append(x)
    spans: dict = {}  # id(ancestor) -> [(start, end, the event that suspends it)]
    timed = _timed(clock, tops, manim)  # one walk of the timeline for every candidate
    for a in tops:
        events = timed.get(id(a), [])
        out, opened = [], None
        for e, at in events:
            if e.kind == "suspend" and opened is None:
                opened = (at, e)
            elif e.kind == "resume" and opened is not None:
                out.append((opened[0], at, opened[1]))
                opened = None
        if opened is not None:
            out.append((opened[0], END, opened[1]))
        spans[id(a)] = [(s0, s1, e) for s0, s1, e in out if before(s0, s1)]
    for run in runs:
        h = run.handle
        for a in tops:
            if a is h or not spans[id(a)] or not any(m is h for m in a.get_family()):
                continue
            for s0, s1, e in spans[id(a)]:
                if before(s0, run.end) and before(run.start, s1):
                    _, fn, site = run.entries[0]
                    verb = "SuspendUpdating" if e.item else "suspend_updating"
                    raise UpdaterRefused(
                        f"{_updater_name(fn)}, attached to {h!r} at {_where(site)}, runs while {a!r} above it is "
                        f"suspended (the {verb} at {_where(e.site)}): Manim's update of {a!r} returns before it "
                        f"reaches {h!r} while {a!r} stays suspended, so Manim does not call {_updater_name(fn)} "
                        "there, and this build would.")


def _cuts(sched, runs) -> list:
    """Each run's window cut to Manim's scene lists (`schedule._Lists.cut`), as Manim calls an
    updater only while its object is on them: `(start, end)`, or None where it is on none over
    the window. A window meeting two spans of the lists (a return), or one the model of the
    lists stops before, is refused there (`_Lists`), as membership is not known."""
    out = []
    clock = sched.clock
    for r in runs:
        got = [r.lists.cut(fn, r.start, r.end) for _, fn, _ in r.entries]
        first = got[0]
        for g in got[1:]:
            if (g is None) != (first is None) or g is not None and not (clock.same(g[0], first[0])
                                                                       and clock.same(g[1], first[1])):
                raise UpdaterRefused(f"the updaters of {r.handle!r} running together from {_where(r.entries[0][2])} "
                                     "are cut to the scene's lists over different spans, so the bake cannot say "
                                     "which of them Manim calls in a frame.")
        out.append(first)
    return out


def _refuse_unkeyed(sched, items) -> None:
    """Under Manim's frame clock, a call the producer makes (`calls`) that no run of its
    updater covers: Manim makes it, and the bake would have no samples to hold what it writes
    (an `AddUpdater(..., call_updater=True)` whose updater is removed or suspended before its
    next frame). Refused by name. A call at the line made there (`updaters._call_now`) or left
    pending (refused by the loop) is not this refusal's."""
    from . import calls
    from .updaters import _UpdaterItem

    t = calls._trace(sched)
    by_handle: dict = {}
    for r in sched.runs():
        by_handle.setdefault(id(r.handle), []).append(r)
    for rec in t.records:
        if t._covering(by_handle.get(id(rec.handle), ()), rec) is not None:
            continue
        if rec.side == "before" and (any(f == rec.fn for _, f in made_at_the_line(rec.handle))
                                     or any(p.fn == rec.fn for p in pending_calls(rec.handle))):
            continue
        it = next((i for i in items if isinstance(i, _UpdaterItem) and i.kind == "add"
                   and getattr(i, "call_updater", False) and i.mobject is rec.handle and i.update_function == rec.fn),
                  None)
        if it is not None:
            raise UpdaterRefused(
                f"{it._text()[:-1]}, call_updater=True) at {_where(it.site)}: Manim calls {_updater_name(rec.fn)} "
                f"once there, at frame {rec.frame}, and it runs no frame of its own after that call (it is removed "
                "or suspended first), so a bake has no samples to hold what the call writes.")
        raise UpdaterRefused(
            f"Manim calls {_updater_name(rec.fn)} on {rec.handle!r} at frame {rec.frame}, where no run of its "
            "updaters covers that call, so a bake has no samples to hold what the call writes.")


def _why(cause, dos) -> str:
    """Why a scene bakes, for its author: the admission's facts, else its `Do`s."""
    from palladion.ir.diagnostics import DiagnosticError

    if isinstance(cause, DiagnosticError):  # its facts, not its remedy, which is the tracer's
        text = str(cause).rpartition(" Fix: ")[0]
        if cause.file is not None:
            text = text.replace(f"{cause.file}:", f"{os.path.basename(cause.file)}:", 1)
        return f"an updater does not trace: {text.rstrip('.')}"
    if cause is not None:
        return f"an updater does not trace: {str(cause).rstrip('.')}"
    if dos:
        return f"{dos[0]._text()} at {_where(dos[0].site)} runs beside its updaters"
    return "a test made it one"


def emit(compiler, handles) -> bool:
    """The emit phase for a bake scene: the loop, where the compile records (`record`), or
    the playback of the samples given. False where the scene does not bake."""
    p = _PLANS.pop(compiler, None)
    if p is None:
        return False
    if p.recording:
        raise _Recorded(_Loop(compiler, p).run())
    _play(compiler, p)
    return True


def _node_index(compiler, handles) -> tuple[dict, list]:
    """Every node the compile may write, numbered: the scene's tree, then the tree of each
    handle the timeline names that is not on it, in order, each in preorder."""
    tops = [compiler.core.root]
    for h in handles:
        n = getattr(h, "node", None)
        while n is not None and n.parent is not None:
            n = n.parent
        if n is not None and not any(n is t for t in tops):
            tops.append(n)
    index, order = {}, []
    for t in tops:
        stack = [t]
        while stack:
            n = stack.pop()
            if id(n) in index:
                continue
            index[id(n)] = len(order)
            order.append(n)
            stack.extend(reversed(n.children))
    return index, order


# -- the builder: one call of a handle's updaters on running views ---------------------------

_CALL = threading.local()  # .family: the family of the call running (the redirection's target)
_REDIRECTS: dict = {}  # a handle's class -> its redirecting subclass
_ORIGINAL: dict = {}  # a redirecting subclass -> the class it stands for


def _redirecting(cls):
    """`cls` with every attribute the author's code reads or sets on an instance served as the
    call running serves it (`BakeFamily.author_get`, `author_set`): the handle itself is the
    argument, so `m is d` holds, and a handle the step reaches by any path (a helper's
    attribute, a closure, a global) is the same object; what its methods read and write is
    its view's, and the author's own attributes are the handle's. SDK code that reaches the
    handle while a call runs is checked (`BakeFamily.check_entry`)."""
    got = _REDIRECTS.get(cls)
    if got is not None:
        return got
    from .updaters import _internal

    def __getattribute__(self, name):
        fam = getattr(_CALL, "family", None)
        if fam is not None and name != "__dict__":
            f = sys._getframe(1)
            if not _internal(f.f_code.co_filename):
                if name == "__class__":  # the author's class, never the stand-in
                    return cls
                return fam.author_get(self, name, f)
            if name != "__class__":
                fam.check_entry(self, f)
        return super(got, self).__getattribute__(name)

    def __setattr__(self, name, value):
        fam = getattr(_CALL, "family", None)
        if fam is not None:
            f = sys._getframe(1)
            if not _internal(f.f_code.co_filename):
                fam.author_set(self, name, value, f)
                return
            fam.check_entry(self, f)
        super(got, self).__setattr__(name, value)

    got = type(cls.__name__, (cls,), {"__getattribute__": __getattribute__, "__setattr__": __setattr__,
                                      "__module__": cls.__module__, "__qualname__": cls.__qualname__})
    _REDIRECTS[cls], _ORIGINAL[got] = got, cls
    return got


@contextlib.contextmanager
def _redirected(handles):
    """Every handle of `handles`' families redirects the author's reads and writes to the call's
    views while the loop runs (`_redirecting`), and stands as itself again after."""
    seen, swapped = set(), []
    stack = list(handles)
    try:
        while stack:
            h = stack.pop()
            if id(h) in seen:
                continue
            seen.add(id(h))
            stack.extend(h.get_family())
            cls = type(h)
            if cls in _ORIGINAL:
                continue
            object.__setattr__(h, "__class__", _stand_in(cls, h))
            swapped.append((h, cls))
        yield
    finally:
        for h, cls in swapped:
            object.__setattr__(h, "__class__", cls)


def _stand_in(cls, h):
    """`cls`'s redirecting subclass (`_redirecting`), or a refusal naming `cls` where making a
    subclass of it raises (an `__init_subclass__` that takes keywords)."""
    try:
        return _redirecting(cls)
    except Exception as e:
        raise UpdaterRefused(f"{cls.__qualname__}'s __init_subclass__ raises {type(e).__name__} ({e}) when the bake "
                             f"makes the subclass of it through which it runs the updaters of {h!r} in Python, so the "
                             "bake cannot run them.") from e


@contextlib.contextmanager
def _original_class(real):
    cls = type(real)
    orig = _ORIGINAL.get(cls)
    if orig is None:
        yield
        return
    object.__setattr__(real, "__class__", orig)
    try:
        yield
    finally:
        object.__setattr__(real, "__class__", cls)


_MISSING = object()


def _data_descriptor(cls, name: str) -> bool:
    """Whether `name` on `cls` is a property or another descriptor that takes a write: it,
    not the instance's own dictionary, answers a read of that name."""
    return hasattr(type(_static(cls, name)), "__set__")


def _static(cls, name: str):
    for k in cls.__mro__:
        if name in k.__dict__:
            return k.__dict__[name]
    return _MISSING


def _owner(cls, name: str):
    for k in cls.__mro__:
        if name in k.__dict__:
            return k
    return None


def _authors_class(k) -> bool:
    """Whether class `k` is the author's (defined outside palladion, Python and the
    libraries it uses)."""
    from .updaters import _author_file

    mod = sys.modules.get(k.__module__)
    f = getattr(mod, "__file__", None)
    return f is not None and _author_file(f)


_SDK_NAMES: dict = {}  # a class -> the instance attributes the SDK keeps on its objects
_SDK_PRIVATE: list = []  # [the private names the SDK sets on any object], once read


def sdk_names(cls) -> frozenset:
    """The instance attributes the SDK's own code keeps on an object of `cls`: the views'
    bookkeeping (`VIEW_BOOKKEEPING`), each name an SDK class of its MRO assigns on its own
    instance (`self.name = ...` in its methods), and each private name any SDK code sets on
    an object (`x._name = ...`, `x.__dict__["_name"] = ...`, `setattr(x, "_name", ...)`).
    The author's own state on a handle is every other name."""
    got = _SDK_NAMES.get(cls)
    if got is not None:
        return got
    import ast
    import inspect

    from palladion.mobject.animate import VIEW_BOOKKEEPING

    names = set(VIEW_BOOKKEEPING) | _sdk_private()
    for k in cls.__mro__:
        if k is object or _authors_class(k):
            continue
        try:
            tree = ast.parse(textwrap_dedent(inspect.getsource(k)))
        except (OSError, TypeError, SyntaxError):
            continue
        for fn in ast.walk(tree):
            if not isinstance(fn, (ast.FunctionDef, ast.AsyncFunctionDef)) or not fn.args.args:
                continue
            me = fn.args.args[0].arg
            for node in ast.walk(fn):
                targets = node.targets if isinstance(node, ast.Assign) else \
                    [node.target] if isinstance(node, (ast.AugAssign, ast.AnnAssign)) else []
                for t in targets:
                    for x in ast.walk(t):
                        if isinstance(x, ast.Attribute) and isinstance(x.value, ast.Name) and x.value.id == me:
                            names.add(x.attr)
    got = _SDK_NAMES[cls] = frozenset(names)
    return got


def textwrap_dedent(src: str) -> str:
    import textwrap

    return textwrap.dedent(src)


def _sdk_private() -> set:
    if not _SDK_PRIVATE:
        import pathlib
        import re

        import palladion

        pats = (re.compile(r"\.(_\w+)\s*(?:[-+*/|&]?=)(?!=)"),
                re.compile(r"__dict__\[\s*[\"'](\w+)[\"']\s*\]\s*=(?!=)"),
                re.compile(r"(?:setattr|__setattr__)\(\s*[\w.]+\s*,\s*[\"'](\w+)[\"']"))
        out: set = set()
        for f in pathlib.Path(palladion.__file__).parent.rglob("*.py"):
            if "tests" in f.parts:
                continue
            text = f.read_text(encoding="utf-8")
            for pat in pats:
                out.update(n for n in pat.findall(text) if n.startswith("_") and not n.startswith("__"))
        _SDK_PRIVATE.append(frozenset(out))
    return set(_SDK_PRIVATE[0])


def _bake_family():
    from palladion.mobject.animate import VIEW_BOOKKEEPING, _family_ids, _View

    from . import updaters

    base = type(updaters._new_family())

    class BakeFamily(base):
        """The views of one baked call: head 1's, made of a handle as it stands as itself, and
        what the author's code reaches through the handles (the module's `_redirecting`)."""

        def _make(self, real):
            with _original_class(real):
                v = super()._make(real)
            made = dict(v.__dict__)
            self.made.append((v, made))
            self.made_from[id(v)] = made
            return v

        # -- the author's reads and writes of a handle ------------------------------------
        def author_get(self, real, name: str, frame):
            """A read by the author's code of `real`'s attribute `name`, in Python's order: a
            descriptor that takes writes (the author's class's, run on the handle itself; the
            SDK's, the view's: a property the call's edits feed), then the handle's own
            dictionary (the author's state as the handle holds it, aliases and in-place edits
            kept; the SDK's own state as the view holds it), then the class (the author's
            methods bound to the handle itself, the SDK's to its view), then an author's
            `__getattr__` on the handle. What the view gives as itself is the handle."""
            if name == "node":
                self.on_node(real, (frame.f_code.co_filename, frame.f_lineno))
            cls = _ORIGINAL.get(type(real), type(real))
            attr = _static(cls, name)
            mine = attr is not _MISSING and _authors_class(_owner(cls, name))
            if hasattr(type(attr), "__set__"):
                return object.__getattribute__(real, name) if mine else self._viewed(real, name)
            own = object.__getattribute__(real, "__dict__")
            if name in own:
                return self._viewed(real, name) if name in sdk_names(cls) else own[name]
            if attr is not _MISSING:
                return object.__getattribute__(real, name) if mine else self._viewed(real, name)
            hook = _static(cls, "__getattr__")
            if hook is not _MISSING and _authors_class(_owner(cls, "__getattr__")):
                return hook(real, name)
            return self._viewed(real, name)

        def _viewed(self, real, name: str):
            v = self.view(real)
            got = getattr(v, name)
            if got is v:
                return real
            if isinstance(got, types.MethodType) and got.__self__ is v:
                meth = got

                def handed(*args, **kwargs):
                    out = meth(*args, **kwargs)
                    return real if out is v else out

                handed.__name__ = getattr(meth, "__name__", name)
                handed.__doc__ = getattr(meth, "__doc__", None)
                return handed
            return got

        def author_set(self, real, name: str, value, frame) -> None:
            """A write by the author's code of `real`'s attribute `name`: through an author's
            `__setattr__` or descriptor, on the handle itself; through the SDK's descriptor (a
            property), on the view, an edit the call records; an attribute of the SDK's own
            (`sdk_names`, or the SDK class's) is refused by name, since a write of it feeds
            the frame through no edit the bake records; any other is the author's state, set
            on the handle, and on its view as the view binds it, so the call's SDK code and
            the next call both see it."""
            if name == "node":
                self.on_node(real, (frame.f_code.co_filename, frame.f_lineno))
            cls = _ORIGINAL.get(type(real), type(real))
            hook = _static(cls, "__setattr__")
            if hook is not _MISSING and _authors_class(_owner(cls, "__setattr__")):
                hook(real, name, value)
                return
            attr = _static(cls, name)
            mine = attr is not _MISSING and _authors_class(_owner(cls, name))
            if hasattr(type(attr), "__set__"):
                if mine:
                    attr.__set__(real, value)
                else:
                    setattr(self.view(real), name, value)
                return
            if name in sdk_names(cls) or (attr is not _MISSING and not mine):
                who_ = getattr(_STEP, "who", None)
                site = (frame.f_code.co_filename, frame.f_lineno)
                raise UpdaterRefused(
                    f"{who_() if who_ is not None else 'a baked call'} at {_where(site)} sets {name} on {real!r}, "
                    "which the SDK keeps for the object itself; a bake records what the object's methods change, "
                    "not a write of that state. Change the object through its methods, and keep the step's own "
                    "state under a name of its own.")
            object.__getattribute__(real, "__dict__")[name] = _unviewed(value)
            v = self.view(real)
            with _original_class(real):
                bound = self._rebound(_unviewed(value), None if not name.startswith("_") else _family_ids(real))
            v.__dict__[name] = bound
            self.made_from.setdefault(id(v), {})[name] = bound

        def check_entry(self, real, frame) -> None:
            """SDK code reached `real` while a call runs: allowed where the author's code
            entered the SDK through a view (a method of the handle, which the handle gives as
            its view's) or through a special method (`for x in m`, `m[0]`, `m == d`), or
            where no author's code is running (the bake's own work). Refused by name where
            the author entered it on the handle itself, through a method taken from the
            handle outside the call (bound before the timeline, or called on its class) or a
            function given the handle: it would read the handle's state as the compile holds
            it, not the frame's."""
            base = getattr(_CALL, "base", None)
            if base is None:  # no author's code is running: the bake's own work
                return
            entry, g = None, frame
            while g is not None and g is not base and _internal_file(g.f_code.co_filename):
                if g.f_code.co_filename == __file__:  # the bake's own frames (a monitor, a handed method)
                    return
                entry, g = g, g.f_back
            if g is None or entry is None:
                return
            co = entry.f_code
            if co.co_name.startswith("__") and co.co_name.endswith("__"):
                return
            first = entry.f_locals.get(co.co_varnames[0], None) if co.co_argcount else None
            if isinstance(first, _View):
                return
            who_ = getattr(_STEP, "who", None)
            who = who_() if who_ is not None else "a baked call"
            site = (g.f_code.co_filename, g.f_lineno) if g is not base else _site(getattr(_STEP, "fn", None))
            if first is real:
                raise UpdaterRefused(
                    f"{who} at {_where(site)} reads {real!r} through {co.co_name}, a method taken from it outside "
                    "the call (bound before the scene ran, called on its class, or reached through super()), which "
                    "reads the object as the compile holds it, not as the frame has it. Call the method on the "
                    "object inside the updater.")
            raise UpdaterRefused(
                f"{who} at {_where(site)} passes {real!r} to {co.co_qualname}, which reads the object as the "
                "compile holds it, not as the frame has it.")

        def on_node(self, real, site):
            """The author's code reached the node behind a handle: a bake records what the
            object's methods change, and the node holds the compile's values, not the frame's,
            so a read of it is stale and a write of it is lost. Refused by name."""
            who = getattr(_STEP, "fn", None)
            name = _updater_name(who) if who is not None else "a Do"
            raise UpdaterRefused(f"{name} reaches the node behind {real!r} at {_where(site)} while it steps; a bake "
                                 "records what the object's methods change, and the node holds the values the "
                                 "compile reads, not the frame's. Change and read the object through its methods "
                                 "(set_x, get_x, set_fill, ...).")

        def __init__(self):
            super().__init__()
            self.made: list = []  # (view, its attributes as made): what the call sets on a handle
            self.made_from: dict = {}  # id(view) -> its attributes as made, as the author's writes keep them

    return BakeFamily


def _internal_file(f: str) -> bool:
    from .updaters import _internal

    return _internal(f)


def _author(fn) -> bool:
    """Whether `fn` is the author's code, which takes the object itself (a functools.partial
    as the function it wraps)."""
    import functools

    from .updaters import _author as author

    while isinstance(fn, functools.partial):
        fn = fn.func
    return author(getattr(fn, "__func__", fn))


_FAMILY = None


def _new_family():
    global _FAMILY
    if _FAMILY is None:
        _FAMILY = _bake_family()
    return _FAMILY()


class Builder:
    """The bake's callout core (the amendment's section (e): one call per order group and frame,
    given the due steps and their dt, returning the writes): `call` runs one handle's updaters
    once on running views whose reads come from `source`, and gives what they wrote. The caller
    keeps the working values (the loop, `_Loop`; under Y the stage's builder session)."""

    def __init__(self, source: running.Source, targets=None):
        self.source = source
        # called with `(id(node), prop) -> node` for what a call wrote and the updater that made
        # each (`origin`), before its values are taken (the loop's refusals that hold whatever
        # the values are)
        self.targets = targets
        self.origin = lambda key: None  # the last call's: `(id(node), prop)` -> the updater that made it

    def call(self, handle, steps, frame: int) -> dict:
        """Runs `steps`, each `(fn, dt)` (`dt` None for an updater that takes none), in order on
        `handle`'s running view, and returns `(id(node), prop) -> (node, components)` for each
        property they wrote; `origin` then names the updater whose step made each value."""
        _refuse_nested()
        fam = _new_family()
        reads = running.ConcreteReads(self.source)
        who = [None]
        made: dict = {}  # (id(node), prop) -> the updater whose step last changed its value
        seen: dict = {}
        _CALL.family = fam
        try:
            with _redirected([handle]), running.concrete(reads), _guards(lambda: _updater_name(who[0])), \
                    _animated_reads(lambda: _updater_name(who[0])):
                for fn, dt in steps:
                    who[0] = fn
                    _STEP.fn = fn
                    # the object itself, Manim's argument, whose methods run on its view; an
                    # updater of the SDK's own (a bound method, `f_always`'s) takes the view
                    arg = handle if _author(fn) else fam.view(handle)
                    _CALL.base = sys._getframe()
                    try:
                        if dt is None:
                            fn(arg)
                        else:
                            fn(arg, dt)
                    finally:
                        _CALL.base = None
                    if len(steps) > 1:  # which step made each value, for the refusals that name it
                        _CALL.family = None
                        try:
                            now = _signatures(fam, reads)
                        finally:
                            _CALL.family = fam
                        for key, sig in now.items():
                            was = seen.get(key)
                            for k, x in enumerate(sig):
                                if was is None or len(was) != len(sig) or was[k] != x:
                                    made[(key, k)] = made[key] = fn
                        seen = now
        finally:
            _CALL.family = None
            _STEP.fn = None
        last = who[0]
        # the updater whose step last changed the value's component `k`, or any of them
        self.origin = lambda key, k=None: made.get(key if k is None else (key, k), last)
        if self.targets is not None:
            self.targets({(id(c.node), c.prop): c.node for _, changes in _changes(fam) for c in changes}, self.origin)
        return _written(fam, reads, self.origin, frame)

    def run_do(self, item) -> None:
        """Runs `item`'s callable (a `Do`) with reads served as a step's; it may change Python
        state only (a handle's base is refused, as after the timeline)."""
        _refuse_nested()
        fam = _new_family()
        reads = running.ConcreteReads(self.source)
        _CALL.family = fam
        try:
            with running.concrete(reads), _guards(lambda: item._text()), _animated_reads(lambda: item._text()):
                _CALL.base = sys._getframe()
                try:
                    item.fn(*item.args, **item.kwargs)
                finally:
                    _CALL.base = None
        finally:
            _CALL.family = None
        for v, changes in _changes(fam):
            c = changes[0]
            raise _diagnostic("BASE_EDIT_AFTER_TIMELINE",
                              f"{item._text()} at {_where(item.site)} changes the {c.prop} of {v._real!r}, the base of "
                              "a handle the timeline took; a Do changes only the Python state a bake reads.",
                              item.site)
        _write_back(fam)


_STEP = threading.local()  # .fn: the updater running in a baked call


def _refuse_nested() -> None:
    """A baked call or `Do` runs one at a time: one begun inside another (from the code a
    step runs) would replace the running call's state, so it is refused before it touches it."""
    if getattr(_CALL, "family", None) is not None:
        raise RuntimeError("a baked call was begun while another runs: the bake runs one call at a time, and a "
                           "step does not begin another")


def _changes(fam) -> list:
    from .updaters import _changes_of

    return _changes_of(fam, fam.builder)


def _written(fam, reads, origin, frame: int) -> dict:
    """`(id(node), prop) -> (node, components)` for each property the call wrote, each refused
    in the name of the updater whose step made its value (`origin`)."""
    out = {}
    for c, s in _before(fam, reads):
        node = c.node
        key = (id(node), c.prop)
        out[key] = (node, _value(c, s, lambda k, key=key: origin(key, k), node, frame))
    _write_back(fam)
    return out


def _before(fam, reads):
    """Each change the call made, with the property's value before the call (the step's
    previous value: the source's, else the traced read, where it varies)."""
    for v, changes in _changes(fam):
        for c in changes:
            node = c.node
            s = reads.prop(node, c.prop)
            if s is None:
                s = tuple(node.read(c.prop, i) for i in range(node._prop(c.prop).components))
            yield c, s


def _signatures(fam, reads) -> dict:
    """`(id(node), prop) -> what the call's change of it now gives` (each component a number,
    or the text of a value that varies), compared from step to step of one call to tell which
    updater made each value; a change whose value cannot be taken is new at every step."""
    out = {}
    for c, s in _before(fam, reads):
        try:
            sig = tuple(x._shown() if running.varies(x) else float(x) for x in _components(c, s))
        except Exception:
            sig = tuple(object() for _ in range(c.node._prop(c.prop).components))
        out[(id(c.node), c.prop)] = sig
    return out  # a component that cannot be taken is `object()`, new at every step


def _components(c, s) -> tuple:
    """A change's value at the end of the call: its target where it tweens to numbers
    (`updaters.Write.step`), else its value at progress 1 from `s`."""
    tween = c.tween
    if tween is not None and not isinstance(tween[1], running.Expr):
        target = tween[1]
        flat = np.ravel(np.asarray(target, dtype=object))
        if all(isinstance(x, (float, int, np.floating, np.integer)) and not isinstance(x, bool) for x in flat):
            return tuple(float(x) for x in flat)
    return tuple(c.value(1.0, tuple(s)))


def _value(c, s, fn_of, node, frame: int) -> tuple:
    """A change's value at the end of the call, as numbers (`_components`), refused where a
    component varies in the name of the updater that made it (`fn_of(component)`)."""
    vals = _components(c, s)
    out = []
    for k, x in enumerate(vals):
        fn = fn_of(k)
        if running.varies(x) and x.has_time:
            site = _site(fn)
            raise _diagnostic("BAKE_ANIMATED_READ",
                              f"{_updater_name(fn)} at {_where(site) if site else 'an unknown line'} writes {c.prop} of "
                              f"{_node_text(node)} from {x._shown()}, which reads {_reads_text(x)}, a value another "
                              "clip animates before or within the bake's window; the bake records numbers each "
                              "frame.", site)
        if running.varies(x):  # a runtime input, which no build gives as a number
            site = _site(fn)
            raise _diagnostic("RUNTIME_INPUT_READ",
                              f"{_updater_name(fn)} writes {c.prop} of {_node_text(node)} from a value that depends "
                              f"on a runtime input ({x._shown()}); a baked table holds numbers.", site)
        out.append(float(x))
    return tuple(out)


def _reads_text(x) -> str:
    """What `x` reads that varies with time, for a refusal: the properties it reads (of
    which node), the scene's time."""
    from palladion.expr import leaves
    from palladion.ir.schema_fb import ExprOp as Op

    out: list = []
    for leaf in leaves(x):
        if leaf.op == Op.Time:
            text = "the scene's time"
        elif leaf.op == Op.Read:
            t = leaf.owner
            node = getattr(t, "node", None)
            if getattr(t, "channel", None) == "property" and node is not None:
                text = f"{_prop_name(node, t.property)} of {_node_text(node)}"
            elif node is not None:
                text = f"the {str(t.channel).replace('_', ' ')} of {_node_text(node)}"
            else:
                continue
        else:
            continue
        if text not in out:
            out.append(text)
    return ", ".join(out) if out else "a value that varies with time"


def _prop_name(node, pid: int) -> str:
    from palladion.core.nodes import Prop

    for k in type(node).__mro__:
        for name, v in vars(k).items():
            if isinstance(v, Prop) and v.pid == pid:
                return name
    return f"property {pid}"


@contextlib.contextmanager
def _animated_reads(who):
    """While the author's code runs in a baked call or a `Do`: a concrete use (`float()`,
    `bool()`, an `if`) by the author's own line of a value that varies with time is
    `BAKE_ANIMATED_READ`, naming the updater, its line, the value and what it reads. SDK
    code's own concrete uses keep root I1's refusal, which it may catch; one that escapes the
    step uncaught becomes `BAKE_ANIMATED_READ` at the step's boundary, chained from it
    (`_escaped`), so the author always meets the bake's code."""
    from palladion.expr import Expr

    real = Expr.__dict__["_concrete"]

    def concrete(self, what: str, hint: str = ""):
        if self.has_time:
            f = sys._getframe(1)
            while f is not None and f.f_code.co_filename in _GUARD_FILES:  # the guard's own (a tuple's too)
                f = f.f_back
            if f is not None and _author_frame(f):
                site = (f.f_code.co_filename, f.f_lineno)
                raise _diagnostic("BAKE_ANIMATED_READ",
                                  f"{who()} at {_where(site)} uses {self._shown()} as a number ({what}) while it "
                                  f"steps, which reads {_reads_text(self)}, a value another clip animates before or "
                                  "within the bake's window; the bake records numbers each frame.", site)
        try:
            return real(self, what, hint)
        except _diagnostic_error() as e:  # SDK code's own use: root I1's refusal, which may escape the step
            if e.code == "TIME_VARYING_READ" and getattr(e, "bake_expr", None) is None:
                e.bake_expr = self  # the value it refuses, carried by the refusal itself
            raise

    Expr._concrete = concrete
    try:
        yield
    except _diagnostic_error() as e:
        if e.code != "TIME_VARYING_READ":
            raise
        raise _escaped(e, who) from e
    finally:
        Expr._concrete = real


def _diagnostic_error():
    from palladion.ir.diagnostics import DiagnosticError

    return DiagnosticError


def _escaped(e, who):
    """Root I1's refusal escaping a baked call or a `Do` uncaught (a concrete use inside code
    the step called, or a refusal raised outside root I1's guard of an expression): the bake's
    `BAKE_ANIMATED_READ`, naming the updater, the author's line (`_escaped_site`), and the
    value and what it reads where the refusal carries the value (`bake_expr`, set as it was
    raised); one that carries none (a property with clips read as a number) is named by its
    own facts."""
    x = getattr(e, "bake_expr", None)
    site = _escaped_site(e)
    at = _where(site) if site is not None else "an unknown line"
    if x is not None:
        what = f"uses {x._shown()} as a number, in code it calls, while it steps, which reads {_reads_text(x)}"
    else:
        what = f"meets root I1's refusal while it steps ({_facts(e)})"
    return _diagnostic("BAKE_ANIMATED_READ",
                       f"{who()} at {at} {what}, a value another clip animates before or within the bake's window; "
                       "the bake records numbers each frame.", site)


def _escaped_site(e):
    """The author's line of an escaping refusal: its own site where that is the author's file;
    else the innermost frame of its traceback in an author's file (a conversion inside the
    standard library, `statistics.fmean`'s, names the library's line); else its own site."""
    from .updaters import _author_file

    if e.file is not None and _author_file(e.file):
        return e.file, e.line
    best, tb = None, e.__traceback__
    while tb is not None:
        f = tb.tb_frame
        if _author_file(f.f_code.co_filename):
            best = (f.f_code.co_filename, tb.tb_lineno)
        tb = tb.tb_next
    if best is not None:
        return best
    return (e.file, e.line) if e.file is not None else None


def _facts(e) -> str:
    """A diagnostic's own message, without its site, code or remedy."""
    text = str(e)
    head = f"{e.code}: "
    if head in text:
        text = text[text.index(head) + len(head):]
    return (text.rpartition(" Fix: ")[0] or text).rstrip(".")


def _guard_files() -> frozenset:
    import palladion.core.nodes as N
    import palladion.expr as X

    return frozenset((X.__file__, N.__file__))


_GUARD_FILES = _guard_files()


def _site(fn):
    from .updaters import _site_of

    return _site_of(_unwrapped(fn)) if fn is not None else None


def _unwrapped(fn):
    """The author's function an updater calls, for its name and line: through a
    `functools.partial`, a decorator's `__wrapped__`, a callable object's `__call__`."""
    import functools

    for _ in range(64):
        if isinstance(fn, functools.partial):
            fn = fn.func
        elif isinstance(fn, (types.FunctionType, types.MethodType)):
            inner = fn.__dict__.get("__wrapped__") if isinstance(fn, types.FunctionType) else None
            if inner is None:
                break
            fn = inner
        elif callable(fn) and not isinstance(fn, type) and isinstance(getattr(type(fn), "__call__", None),
                                                                     types.FunctionType):
            fn = type(fn).__call__
        else:
            break
    return fn


def _updater_name(fn) -> str:
    return _named(_unwrapped(fn))


def _node_text(node) -> str:
    return f"{node.type_name}[{node.key!r}]" if getattr(node, "key", None) else node.type_name


def _write_back(fam) -> None:
    """What the call set on a handle's own attributes (the author's state on it, as Manim's
    object keeps it) is kept on the handle for the next call: a public attribute the call
    rebound, or one it added; the view's own bookkeeping is not."""
    from palladion.mobject.animate import VIEW_BOOKKEEPING

    for v, made in fam.made:
        real = v.__dict__["_real"]
        d = v.__dict__
        for name, val in d.items():
            if name in VIEW_BOOKKEEPING or name in made and made[name] is val:
                continue
            if name.startswith("_") and name in real.__dict__:
                continue  # the handle's own state, which the views keep apart
            real.__dict__[name] = _unviewed(val)


def _unviewed(val):
    """`val` with each view in it (at any depth of a list, tuple, dict or set) as its handle."""
    real = getattr(val, "__dict__", {}).get("_real") if hasattr(val, "__dict__") else None
    if real is not None and "_vs" in val.__dict__:
        return real
    if type(val) in (list, tuple, set, frozenset):
        return type(val)(_unviewed(x) for x in val)
    if type(val) is dict:
        return {k: _unviewed(x) for k, x in val.items()}
    return val


# -- the guards a baked call runs under -----------------------------------------------------

@contextlib.contextmanager
def _guards(who):
    """What a baked call may not do, each refused at the author's line: make or remove a
    mobject (`BAKE_MAKES_MOBJECT`), edit the updaters' schedule (`BAKE_EDITS_UPDATERS`, raised
    by `updaters._refuse_in_step`, which reads `_STEP`), make an unseeded generator
    (`BAKE_UNSEEDED_GENERATOR`)."""
    from palladion.mobject.handle import Mobject
    from palladion.timeline.animation import Item
    from palladion.timeline.scene import Scene

    from .updaters import _internal

    saved = [(Mobject, "__init__"), (Mobject, "copy"), (Mobject, "deepcopy"), (Mobject, "__deepcopy__"),
             (Mobject, "__copy__"), (Mobject, "__reduce_ex__"), (Mobject, "__reduce__"), (Mobject, "add"),
             (Mobject, "add_to_back"), (Mobject, "remove"), (Scene, "add"), (Scene, "remove"), (Item, "__init__")]
    real = {(c, n): c.__dict__.get(n, _MISSING) for c, n in saved}

    def refuse(what):
        site = _author_site()
        raise _diagnostic("BAKE_MAKES_MOBJECT",
                          f"{who()} at {_where(site) if site else 'an unknown line'} {what} while it steps; a package "
                          "has a fixed set of nodes.", site)

    def made(self, *args, **kwargs):
        refuse(f"makes a {class_name(self)}")

    def class_name(self) -> str:  # the author's class, of a view or a stood-in handle
        real = self.__dict__.get("_real", self)
        return _ORIGINAL.get(type(real), type(real)).__name__

    def copied(self, *args, **kwargs):
        refuse(f"makes a copy of {class_name(self)}")

    def membership(name, verb):
        orig = real[(Mobject, name)]

        def call(self, *mobjects, **kwargs):
            if _internal(sys._getframe(1).f_code.co_filename):  # the build's own, not the author's
                return orig(self, *mobjects, **kwargs)
            refuse(f"{verb} {', '.join(repr(m) for m in mobjects)} {'to' if verb == 'adds' else 'from'} {self!r}")

        return call

    def listed(name, verb):
        def call(self, *mobjects, **kwargs):
            refuse(f"{verb} {', '.join(repr(m) for m in mobjects)} {'to' if verb == 'adds' else 'from'} the scene")

        return call

    def item(self, *args, **kwargs):  # reached through the class's own constructors, whoever calls them
        site = _author_site()
        raise UpdaterRefused(f"{who()} at {_where(site) if site else 'an unknown line'} makes a {type(self).__name__} "
                             "while it runs; the timeline is fixed when the scene is built, and a bake's call or a "
                             f"Do changes only Python state. Put the {type(self).__name__} on the timeline, between "
                             "two children of the scene's root Sequential.")

    from palladion.mobject import animate as A

    membership_error = A._membership

    def view_membership(real_, name, via=".animate"):  # a view's own refusal of a change of members
        if name == "remove":
            return refusal_of(f"removes a member from {real_!r}")
        if name in ("add", "insert", "add_to_back", "add_background_rectangle"):
            return refusal_of(f"adds a member to {real_!r}")
        return membership_error(real_, name, via)

    def refusal_of(what):
        site = _author_site()
        return _diagnostic("BAKE_MAKES_MOBJECT", f"{who()} at {_where(site) if site else 'an unknown line'} {what} "
                           "while it steps; a package has a fixed set of nodes.", site)

    def reduced(self, *args, **kwargs):  # copy.copy, copy.deepcopy's fallback, pickle
        refuse(f"makes a copy of {class_name(self)}")

    A._membership = view_membership
    Mobject.__init__, Mobject.copy, Mobject.deepcopy, Mobject.__deepcopy__ = made, copied, copied, copied
    Mobject.__copy__, Mobject.__reduce_ex__, Mobject.__reduce__ = copied, reduced, reduced
    Mobject.add, Mobject.add_to_back, Mobject.remove = (membership("add", "adds"), membership("add_to_back", "adds"),
                                                        membership("remove", "removes"))
    Scene.add, Scene.remove = listed("add", "adds"), listed("remove", "removes")
    Item.__init__ = item
    _STEP.who = who
    try:
        with _watching(who):
            yield
    finally:
        for (c, n), f in real.items():
            if f is _MISSING:
                delattr(c, n)
            else:
                setattr(c, n, f)
        A._membership = membership_error
        _STEP.who = None


def refuse_schedule_edit(handle, method: str) -> None:
    """`updaters._refuse_in_step`'s answer while a baked call runs: `BAKE_EDITS_UPDATERS`."""
    who = getattr(_STEP, "who", None)
    if who is None:
        return
    site = _author_site()
    real = getattr(handle, "__dict__", {}).get("_real", handle)
    raise _diagnostic("BAKE_EDITS_UPDATERS",
                      f"{who()} at {_where(site) if site else 'an unknown line'} calls {method} on {real!r} while it "
                      "steps.", site)


# -- the loop ----------------------------------------------------------------------------------

def _frames(compiler, x, what: str) -> tuple[int, int]:
    """The first and last frame of `x`, an item of the timeline or a core interval (a clip's,
    a suspension's), for the bake's checks: the solve's frames on the default clock; under
    Manim's frame clock its root child's (`Compiler.root_child`, `first_frame`, `frames`), on
    whose frames a play's leaf runs there (the frame-clock plan's B4), an interval read as the
    item it belongs to. Where neither places it the scene is refused by name: a check that
    cannot read its frames does not pass. An item with no interval of its own (a lagged
    group's member) answers as the nearest item above it that has one."""
    from palladion.core import timing as T

    if compiler.frame_clock == "manim":
        item = _item_of(compiler, x) if isinstance(x, T.Interval) else x
        if item is not None:
            try:
                child = compiler.root_child(item)
                a = compiler.first_frame(child)
                return a, a + (compiler.frames(child) if compiler._positive(child) else 0)
            except (ValueError, KeyError) as e:
                raise _unplaced(what, e) from e
        raise _unplaced(what, None)
    target = x
    ivs = compiler.__dict__.get("intervals", {})
    while not isinstance(target, T.Interval) and ivs.get(id(target)) is None \
            and ivs.get(id(compiler.stood.get(id(target), target))) is None:
        place = compiler.places.get(id(target))  # no interval of its own (a lagged group's member)
        if place is None or place.parent is None:
            raise _unplaced(what, None)
        target = place.parent
    try:
        return compiler.solved_frame(target, "start"), compiler.solved_frame(target, "end")
    except (ValueError, RuntimeError) as e:
        if isinstance(e, solve_missing()):  # no solver here: the environment's, not the scene's
            raise
        raise _unplaced(what, e) from e


def _clip_text(c, node) -> str:
    return f"the clip of {c.prop.name} of {_node_text(node)} at {_where(c.site)}"


def solve_missing():
    from palladion.timeline.solve import SolverMissing

    return SolverMissing


def _item_of(compiler, iv):
    """The timeline item whose interval (its own, or its frame-clock clock's) `iv` is."""
    ivs = compiler.__dict__.get("intervals", {})
    for it in [*compiler.items, *compiler.__dict__.get("_wrappers", ())]:
        if ivs.get(id(it)) is iv:
            return it
    for it_id, clock in compiler.__dict__.get("_f1", {}).items():
        if clock.interval is iv or clock.own is iv:
            for it in compiler.items:
                if id(it) == it_id:
                    return it
    return None


def _unplaced(what: str, cause) -> UpdaterRefused:
    why = f" ({cause})" if cause is not None else ""
    return UpdaterRefused(f"the bake cannot place {what} on the scene's frames{why}, so it cannot check what the "
                          "bake's samples meet there.")


BEFORE, AFTER = -math.inf, math.inf  # a call before every instant of its frame, or after every one


def _precedes(i, at):
    """Whether the instant at root child `i` comes before a call standing at `at` (`_Working.side`):
    True, False, or None where the order is not known."""
    if at == AFTER:
        return True
    if at == BEFORE:
        return False
    if i is None:
        return None
    if isinstance(at, tuple):  # ("body", the indices of the items that make calls at the instant)
        idx = at[1]
        return True if min(idx) > i else False if max(idx) < i else None
    return i < at


def _root_index(compiler, item):
    """The index among the root's children (`Compiler.root_child`, B2's flattening) of the
    child that holds `item`; None where it has none."""
    if item is None:
        return None
    try:
        kids, _ = compiler._root_children()
        child = compiler.root_child(item)
    except Exception:  # not placed on the root: its order is not known
        return None
    return next((j for j, k in enumerate(kids) if k is child), None)


class _Working:
    """The loop's working values (`running.Source`): each property a bake wrote, as numbers,
    where no clip other than the bake writes it between that write and the frame (one does
    across the gap between two windows of its updaters: an animation, an instant edit); else
    its base where no such clip writes it at or before the frame; None (it varies with time)
    otherwise."""

    def __init__(self, compiler):
        self.compiler = compiler
        self.values: dict = {}  # (id(node), prop) -> components
        self.last: dict = {}  # (id(node), prop) -> the frame of the bake's last write of it
        self.after: dict = {}  # (id(node), prop) -> where that write stood among its frame's instants
        self.frame = 0
        # where the call running stands among the frame's instants (`_Loop.run`): BEFORE or AFTER
        # them all, the root child index of a `Do`, or ("body", indices) for a call an item makes
        # at the instant (`AddUpdater(..., call_updater=True)`, `ResumeUpdating`) under Manim's clock
        self.side = BEFORE
        self.reader = None  # what the call running is, for a refusal of an order not known
        self._first: dict = {}  # (id(node), prop) -> the first frame a clip other than the bake writes it
        self._spans: dict = {}  # (id(node), prop) -> the frames of each clip other than the bake's
        self._instants: dict = {}  # (id(node), prop) -> those frames, each clip's root child and the clip

    def write(self, node, prop: str, value: tuple, frame: int) -> None:
        key = (id(node), prop)
        self.values[key], self.last[key], self.after[key] = value, frame, self.side

    def read(self, node, prop: str):
        key = (id(node), prop)
        got = self.values.get(key)
        if got is not None:
            last = self.last[key]
            if self._written_between(node, prop, last, self.frame) or \
                    self._instant_between(node, prop, last, self.after[key], self.frame, self.side):
                return None
            return got
        if self._first_clip(node, prop) <= self.frame:
            return None
        b = node.base(prop)
        if type(b).__name__ == "FromCurrent":
            from palladion.core.nodes import UNSET

            b = UNSET[node._prop(prop).pid]
        comps = tuple(b) if isinstance(b, tuple) else (b,)
        out = []
        for c in comps:
            if isinstance(c, running.Expr):
                if c.has_time or c.has_runtime_input:
                    return None
                c = float(c)
            out.append(float(c))
        return tuple(out)

    def _written_between(self, node, prop: str, last: int, frame: int) -> bool:
        """Whether a clip other than the bake writes `prop` of `node` at a frame strictly between
        the bake's last write, at `last`, and `frame` (a clip that meets either end overlaps a
        window of the bake, the two writers' refusal, `_Loop._first_write`)."""
        if frame - last < 2:
            return False
        spans = self._spans_of(node, prop)
        return any(a <= frame - 1 and b >= last + 1 for a, b in spans)

    def _instant_between(self, node, prop: str, last: int, last_at, frame: int, at) -> bool:
        """Whether a zero-length clip other than the bake's (an instant edit) writes `prop` of
        `node` between the bake's last write, at frame `last`, and a read at `frame`: at a
        frame, an instant stands after the calls before the boundary and before those after it,
        and among the boundary's items in the timeline's order (a `Do`, a call an item makes
        there). Where that order is not known, the read is refused by name."""
        if frame < last:
            return False
        for (a, b), i, c in self._instants_of(node, prop):
            if a != b:
                continue
            if a != last:  # after the bake's write, or before it
                after = a > last
            else:
                p = _precedes(i, last_at)
                after = None if p is None else not p
            before = a < frame if a != frame else _precedes(i, at)
            if after is False or before is False:
                continue
            if after and before:
                return True
            raise UpdaterRefused(f"{self.reader or 'a baked call'} reads {prop} of {_node_text(node)} at frame "
                                 f"{frame}, which {_clip_text(c, node)} sets at once there, and the bake does not "
                                 "know whether Manim makes the call before the edit or after it.")
        return False

    def _instants_of(self, node, prop: str) -> list:
        """`((first frame, last frame), root child index or None, clip)` of each clip of `prop` of
        `node` other than the bake's."""
        key = (id(node), prop)
        got = self._instants.get(key)
        if got is None:
            got = self._instants[key] = [(_frames(self.compiler, c.interval, _clip_text(c, node)),
                                          _root_index(self.compiler, _item_of(self.compiler, c.interval)), c)
                                         for c in node.clips(prop)]
        return got

    def _spans_of(self, node, prop: str) -> list:
        key = (id(node), prop)
        spans = self._spans.get(key)
        if spans is None:
            spans = self._spans[key] = [_frames(self.compiler, c.interval, _clip_text(c, node))
                                        for c in node.clips(prop)]
        return spans

    def _first_clip(self, node, prop: str) -> float:
        key = (id(node), prop)
        got = self._first.get(key)
        if got is None:
            got = math.inf
            for c in node.clips(prop):
                got = min(got, _frames(self.compiler, c.interval, _clip_text(c, node))[0])
            self._first[key] = got
        return got


def _run_frames(p: _Plan, i: int):
    """Run `i`'s first and last frame: its window cut to the lists on the default clock
    (`_Plan.cuts`; None where it is on none), its solved frames under Manim's clock."""
    sched, run = p.sched, p.runs[i]
    if p.cuts is None:
        return sched.frames(run)
    got = p.cuts[i]
    if got is None:
        return None
    sched.compiler.require_solve()
    return sched._frame_of(got[0]), sched._frame_of(got[1])


class _Loop:
    """The first builder run's loop over a bake scene (the module's docstring)."""

    def __init__(self, compiler, p: _Plan):
        self.compiler, self.p = compiler, p
        self.working = _Working(compiler)
        self.builder = Builder(self.working, self._targets)
        self.plays: list = []
        self.current = None
        self.history: dict = {}  # (id(node), prop) -> {frame: components at the frame's end}
        self.writers: dict = {}  # (id(node), prop) -> {run index}
        self.sites: dict = {}  # (id(node), prop) -> the last writer's site
        self.overlaps: dict = {}  # (id(node), prop) -> (frame, refusal): another clip writes it there
        self.window_of: dict = {}  # (id(node), prop) -> the window of the run that last wrote it

    def run(self) -> Samples:
        p, sched = self.p, self.p.sched
        index = self.index = {id(r): i for i, r in enumerate(p.runs)}
        self.frames = [_run_frames(p, i) for i in range(len(p.runs))]
        windows = None if p.cuts is None else {id(r): self.frames[i] for i, r in enumerate(p.runs)}
        self.held = {i: self._held(r) for i, r in enumerate(p.runs)}
        self.plays = self._plays()
        dos = {}
        for d in p.dos:
            dos.setdefault(_frames(self.compiler, d, f"{d._text()} at {_where(d.site)}")[0], []).append(d)
        last = max([w[1] for w in self.frames if w is not None] + list(dos), default=0)
        fam = [x for h in p.handles for x in h.get_family()]
        self.pending = {id(x): list(pending_calls(x)) for x in fam if pending_calls(x)}
        self.made_at_line = {id(x): [fn for _, fn in made_at_the_line(x)] for x in fam if made_at_the_line(x)}
        with _redirected(p.handles):
            for k in range(last + 1):
                self.working.frame = k
                calls = [rc for rc in sched.frame_calls(k, windows) if self._due(rc[1])]
                cut = next((j for j, (_, c) in enumerate(calls)
                            if c.side == "after" or c.phase == "first_frame"), len(calls))
                self._calls(calls[:cut], index, k, BEFORE)
                for d in dos.get(k, ()):  # among the frame's instants, in the timeline's order
                    self.working.side, self.working.reader = _root_index(self.compiler, d), d._text()
                    self.builder.run_do(d)
                self._calls(calls[cut:], index, k, AFTER)
                for key, v in self.working.values.items():
                    self.history.setdefault(key, {})[k] = v
        for _, refusal in self.overlaps.values():  # the step clip holds its value over the whole window
            raise refusal
        for left in self.pending.values():
            for c in left:
                raise UpdaterRefused(f"{c.verb} at {_where(c.site)} could not run {_updater_name(c.fn)} at its line, "
                                     f"since it reads a value only the scene's run gives ({c.why}), and the updater "
                                     "is not attached when the scene starts, where a bake would make the call.")
        return self._samples()

    def _due(self, c) -> bool:
        """Whether the loop makes call `c`: every call but one of the script's at the line
        (CALL_UPDATER, BODY_RESUME at frame 0) that was made there (`updaters._call_now`); one
        left pending there is made here, once, in the script's order, as is a timeline item's
        (an `AddUpdater` with `call_updater`, a `ResumeUpdating`), which nothing made before."""
        if c.phase not in (CALL_UPDATER, BODY_RESUME):
            return True
        fn = self._fn_of(c)
        made = self.made_at_line.get(id(c.bound), [])
        for j, f in enumerate(made):
            if f is fn:
                del made[j]
                return False
        left = self.pending.get(id(c.bound), [])
        for j, pc in enumerate(left):
            if pc.fn is fn:
                del left[j]
        return True

    def _fn_of(self, c):
        for r in self.p.runs:
            if r.handle is c.bound:
                for key, fn, _ in r.entries:
                    if key == c.key:
                        return fn
        return None

    def _calls(self, calls, index, k, side) -> None:
        def at(c):  # a call an item makes at the instant stands among the boundary's items, in their order
            body = c.side is None and c.phase in (CALL_UPDATER, BODY_RESUME) and self._body_items(k)
            return ("body", body) if body else side

        j = 0
        while j < len(calls):
            run, c = calls[j]
            group = [c]
            # one call of the builder per run of calls on one handle at one place among the instants
            while j + len(group) < len(calls) and calls[j + len(group)][0] is run \
                    and calls[j + len(group)][1].bound is c.bound and at(calls[j + len(group)][1]) == at(c):
                group.append(calls[j + len(group)][1])
            j += len(group)
            fns = {key: fn for key, fn, _ in run.entries}
            steps = [(fns[g.key], g.dt) for g in group]
            self.working.side = at(c)
            self.working.reader = _updater_name(steps[0][0])
            if c.bound is not run.handle:
                raise UpdaterRefused(f"{_updater_name(steps[0][0])} is called on a live copy of {run.handle!r}, "
                                     "which a bake does not draw yet: the copies' writes reach the picture through "
                                     "the live rule, not built yet.")
            self.current = (run, k)
            writes = self.builder.call(run.handle, steps, k)
            self._refuse_held(run, k)  # also where the call wrote nothing
            for key, (node, value) in writes.items():
                fn = self.builder.origin(key)  # the updater whose step made the value
                pending = self.overlaps.get(key)
                if pending is not None and k >= pending[0]:
                    raise pending[1]
                self._check_finite(lambda i, key=key: self.builder.origin(key, i), node, key[1], value, k)
                if id(node) not in self.p.nodes:
                    raise UpdaterRefused(f"{_updater_name(fn)} writes {key[1]} of {_node_text(node)}, a node "
                                         "on no tree the compile writes, so nothing draws it.")
                window = self.frames[index[id(run)]]
                if self.window_of.get(key) != window:  # its first write in this window: checked anew
                    self._first_write(node, key, k, fn, window)
                    self.window_of[key] = window
                self.working.write(node, key[1], value, k)
                self.writers.setdefault(key, set()).add(index[id(run)])
                self.sites[key] = _site(fn)

    def _body_items(self, k: int) -> tuple:
        """The root child indices of the items that make calls at frame `k`'s instant (an
        `AddUpdater` with `call_updater`, a `ResumeUpdating`), in order."""
        got = self.__dict__.setdefault("_bodies", None)
        if got is None:
            from .updaters import _UpdaterItem

            got = self._bodies = {}
            kids, _ = self.compiler._root_children()
            for j, kid in enumerate(kids):
                if isinstance(kid, _UpdaterItem) and (kid.kind == "resume" or getattr(kid, "call_updater", False)):
                    a = _frames(self.compiler, kid, f"{kid._text()} at {_where(kid.site)}")[0]
                    got.setdefault(a, []).append(j)
        return tuple(got.get(k, ()))

    def _first_write(self, node, key, k: int, fn, window) -> None:
        """A bake's first write of a property, at frame `k` of its run's `window`: no clip other
        than the bake writes the property within the window (a zero-length one at its first
        frame is the first sample's instant, `_refuse_first_conflict`), and where the first
        write comes after the window opens, the value before it is known (its base, where no
        other clip writes it by then)."""
        f0, f1 = window
        for c in node.clips(key[1]):
            a, b = _frames(self.compiler, c.interval, _clip_text(c, node))
            if a == b == f0 == k or b < k or a > f1 or (b == k and a < b):
                continue  # the instant, before the window, after it, or ending where the step starts
            # raised from the first frame they share, after that frame's other refusals
            self.overlaps.setdefault(key, (max(a, k), UpdaterRefused(
                f"{_updater_name(fn)} writes {key[1]} of {_node_text(node)} at frames {k} to {f1}, and the item at "
                f"{_where(c.site)} writes it at frames {a} to {b}: two writers of one property in one frame. Move "
                "the item outside the updater's window.")))
            break
        if k == f0:
            return
        before = self.working.read(node, key[1])
        if before is None:
            raise UpdaterRefused(f"{_updater_name(fn)} first writes {key[1]} of {_node_text(node)} at frame {k}, after "
                                 f"its window opens at frame {f0}, and a clip other than the bake writes the property "
                                 "before then, so the value it holds in between is not known when the scene is "
                                 "built. Write the property from the updater's first call.")
        hist = self.history.setdefault(key, {})
        for j in range(f0, k):
            hist.setdefault(j, before)

    def _check_finite(self, fn_of, node, prop, value, k) -> None:
        prev = self.working.values.get((id(node), prop))
        for c, x in enumerate(value):
            before = prev[c] if prev is not None else None
            if math.isfinite(x) and (before is None or math.isfinite(x - before)):
                continue
            fn = fn_of(c)
            site = _site(fn)
            what = "a value that is not finite" if not math.isfinite(x) else "a value whose change from the frame " \
                "before overflows"
            raise _diagnostic("STEP_NOT_FINITE",
                              f"{_updater_name(fn)} writes {x!r} to component {c} of {prop} of {_node_text(node)} at "
                              f"frame {k} ({what}; the frame before: {before!r}); a baked table holds finite numbers "
                              "whose neighbouring differences are finite.", site)

    def _held(self, run):
        """`(frame, refusal)` for a run whose handle a play suspends within its window, raised at
        the run's first call from that play's first frame on (after the call's writes are
        checked against the plays, `_refuse_live_object`); None for a run no play holds. The
        bake does not step around a hold yet (head 1 splits a traced step clip around it; the
        default clock's calls do not skip it)."""
        from .schedule import suspenders

        h = run.handle
        for x in h.get_family():
            node = getattr(x, "node", None)
            if node is None:
                continue
            got = [(it, iv) for it, iv in suspenders(self.compiler, node)
                   if not self.p.sched.clock.disjoint(it, iv, run.start, run.end)]
            if got:
                from .updaters import _play

                it, iv = got[0]
                fn = run.entries[0][1]
                # under Manim's clock a suspension's span not an item's own is read as its item's
                manim_unmapped = self.compiler.frame_clock == "manim" and _item_of(self.compiler, iv) is None
                a = _frames(self.compiler, it if manim_unmapped else iv, f"{_play(it)}'s hold")[0]
                return a, UpdaterRefused(f"{_updater_name(fn)} steps {h!r} in Python, and {_play(it)} at "
                                         f"{_where(it.site)} suspends it within its window: a bake does not step "
                                         "around a hold yet.")
        return None

    def _plays(self) -> list:
        """`(first frame, last frame, item, ids of the nodes it animates)` for each play of
        positive length: its subjects' nodes and every node beneath them."""
        from palladion.timeline.animation import Animation

        from .do import Do
        from .updaters import _UpdaterItem

        out = []
        for it in self.compiler.items:
            if not isinstance(it, Animation) or isinstance(it, (_UpdaterItem, Do)):
                continue
            a, b = _frames(self.compiler, it, f"{type(it).__name__} at {_where(it.site)}")
            if b <= a:
                continue
            ids, stack = set(), list(it.subjects())
            while stack:
                n = stack.pop()
                if id(n) not in ids:
                    ids.add(id(n))
                    stack.extend(n.children)
            if ids:
                out.append((a, b, it, ids))
        return out

    def _targets(self, targets, origin) -> None:
        run, k = self.current
        self._refuse_live_object(targets, run, origin, k)
        self._refuse_held(run, k)

    def _refuse_held(self, run, k: int) -> None:
        held = self.held[self.index[id(run)]]
        if held is not None and k >= held[0]:
            raise held[1]

    def _refuse_live_object(self, targets, run, origin, k: int) -> None:
        """A write by a baked call, at frame `k`, of a node a play animates over frames that hold
        `k`, made by another object's updater: Manim's play rewrites the object from its copies
        in that frame, so the release draws the play's value, not the write. Refused by name,
        facts only (`BAKE_LIVE_OBJECT_WRITE`). A write of the call's own object, by any name
        (the argument is the object itself), is the hold's refusal while the bake draws no
        copies (`_refuse_held`)."""
        if not self.plays or not targets:
            return
        own = {id(x.node) for x in run.handle.get_family() if getattr(x, "node", None) is not None}
        for (nid, prop), node in targets.items():
            if self._argument_reaches(node, own):
                continue
            for a, b, it, ids in self.plays:
                if a <= k <= b and nid in ids:
                    from .updaters import _play

                    fn = origin((nid, prop))
                    raise _diagnostic("BAKE_LIVE_OBJECT_WRITE",
                                      f"{_updater_name(fn)} writes {prop} of {_node_text(node)} at frame {k} through "
                                      f"{self._path(node, run)}, while {_play(it)} at {_where(it.site)} animates "
                                      f"{_node_text(node)} over frames {a} to {b}; Manim's play rewrites it from its "
                                      "copies in that frame, so the release draws the play's value there, not this "
                                      "write.", _site(fn))

    def _argument_reaches(self, node, own) -> bool:
        n = node
        while n is not None:
            if id(n) in own:
                return True
            n = n.parent
        return False

    def _path(self, node, run) -> str:
        return f"another object's updater (it is called on {run.handle!r})"

    def _samples(self) -> Samples:
        p = self.p
        tracks = []
        for key, runs in self.writers.items():
            spans = sorted((self.frames[i], i) for i in runs)
            # the union of the writers' windows, each connected stretch one track
            groups: list = []
            for (f0, f1), i in spans:
                if groups and f0 <= groups[-1][1]:
                    g = groups[-1]
                    groups[-1] = (g[0], max(g[1], f1), g[2], i if f1 >= g[1] else g[3], max(g[4], p.runs[i].place))
                else:
                    groups.append((f0, f1, i, i, p.runs[i].place))
            hist = self.history.get(key, {})
            for f0, f1, a, b, place in groups:
                values = tuple(_canon(hist[k]) for k in range(f0, f1 + 1))
                tracks.append(Track(p.nodes[key[0]], key[1], a, b, place, (f0, f1), values, self.sites.get(key)))
        tracks.sort(key=lambda t: (t.place, t.node, t.prop, t.frames))
        return Samples(tuple(tracks))


def _canon(v: tuple) -> tuple:
    return tuple(0.0 if x == 0 else x for x in v)  # every -0.0 as +0.0


# -- playback ----------------------------------------------------------------------------------

def _play(compiler, p: _Plan) -> None:
    """Writes each track as a step clip reading its table, with its first sample an instant at
    the clip's start (the module's docstring)."""
    from palladion.core import Updater

    from .schedule import _span

    sched, runs = p.sched, p.runs
    updaters_by_place: dict = {}
    own: set = set()  # the clips this playback writes: not a body item's
    for t in p.samples.tracks:
        a, b = runs[t.start], runs[t.end]
        wa, wb = _run_frames(p, t.start), _run_frames(p, t.end)
        if wa is None or wb is None:
            raise UpdaterRefused(f"the samples of {t.prop} of node {t.node} were recorded over frames {t.frames[0]} to "
                                 f"{t.frames[1]}, where this compile finds the updater's object on none of the scene's "
                                 "lists: the two runs of the script differ.")
        f0, f1 = wa[0], wb[1]
        if (f0, f1) != tuple(t.frames):
            raise UpdaterRefused(f"the samples of {t.prop} of node {t.node} were recorded over frames {t.frames[0]} to "
                                 f"{t.frames[1]}, and this compile solves {f0} to {f1}: the two runs of the script "
                                 "differ.")
        node = p.by_index[t.node]
        fn = a.entries[0][1]
        site = t.site
        pa = a.start if p.cuts is None else p.cuts[t.start][0]
        pb = b.end if p.cuts is None else p.cuts[t.end][1]
        iv = _span(compiler, sched.clock, pa, pb, fn)
        if not _refuse_first_conflict(compiler, node, t, f0, a, own):  # an equal write there is the instant
            own.add(id(_instant(compiler, node, t.prop, t.values[0], iv, site)))
        n = f1 - f0
        if n == 0:
            continue
        u = updaters_by_place.setdefault(t.place, Updater(key=(float(t.place),)))
        own.add(id(node.step(t.prop, _playback(t.values), during=iv, updater=u, site=site)))


def _instant(compiler, node, prop: str, value: tuple, iv, site) -> None:
    core = compiler.core
    beat = core.beat(0, label="bake first sample", site=site)
    core.constrain(iv.start, beat.start, lo=0, hi=0, label="bake first sample", site=site)
    v = value[0] if len(value) == 1 else value
    return node.tween(prop, start=v, to=v, during=beat, site=site)


def _playback(values: tuple):
    """The step that reads `values` (one per frame from the clip's first) at
    j = floor(elapsed / dt + 0.5), exactly: the table padded to 2^m + 1 samples over [0, 2^m]."""
    from palladion.expr import SampledTable, floor, sampled

    n = len(values) - 1
    m = max(1, math.ceil(math.log2(n))) if n > 1 else 1
    while (1 << m) < n:
        m += 1
    rows = list(values) + [values[-1]] * ((1 << m) + 1 - len(values))
    table = SampledTable(0.0, float(1 << m), np.asarray(rows, dtype=np.float64))
    dims = len(values[0])

    def step(s):
        j = floor(s.elapsed / s.dt + 0.5)
        return tuple(sampled(table, j, c) for c in range(dims))

    return step


def _refuse_first_conflict(compiler, node, t: Track, f0: int, run, own=frozenset()) -> bool:
    """A body item that writes the property at the clip's first instant a value other than
    the first sample (by bytes): refused, facts only (`BAKE_FIRST_SAMPLE_CONFLICT`). True
    where one writes the same bytes there: that write is the first sample's instant."""
    first = t.values[0]
    equal = False
    for c in node.clips(t.prop):
        if c.kind != "tween" or id(c) in own:
            continue
        a, b = _frames(compiler, c.interval, _clip_text(c, node))
        if a != f0 or b != f0:
            continue
        end = c.end
        comps = tuple(end) if isinstance(end, (tuple, list)) else (end,)
        try:
            same = len(comps) == len(first) and all(np.float64(x).tobytes() == np.float64(y).tobytes()
                                                    for x, y in zip(comps, first, strict=True))
        except (TypeError, ValueError):
            same = False
        if same:
            equal = True
            continue
        fn = run.entries[0][1]
        site = c.site
        raise _diagnostic("BAKE_FIRST_SAMPLE_CONFLICT",
                          f"the item at {_where(site)} sets {t.prop} of {_node_text(node)} to {_shown(comps)} at frame "
                          f"{f0}, and {_updater_name(fn)}'s first step leaves it at {_shown(first)}, which Manim draws "
                          "there.", site if site and site[1] else None)
    return equal


def _shown(comps) -> str:
    return "(" + ", ".join(repr(x) for x in comps) + ")" if len(comps) != 1 else repr(comps[0])


__all__ = ["Builder", "Samples", "Track", "forced", "provide", "record", "seed_generators"]

# a dataclass's fields are read by the runner's hand-over (stage 2)
_FIELDS = tuple(f.name for f in dataclasses.fields(Track))
