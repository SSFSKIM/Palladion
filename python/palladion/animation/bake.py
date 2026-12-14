"""The Python stepped bake, its first stage (C3 AD13; the amendment of 2026-12-12, section (a);
V5's M1 page, section 1a's stage 1): the updaters the tracer cannot follow, run in Python on
the author's own objects once per call Manim makes, and played back from what they wrote.

**Which scenes bake.** A scene is a bake scene when an updater does not trace (the admission
refuses it, any clause but 2, whose carrier has no node to write) or when it holds a `Do` and
an updater (the stage page's section 1, item 1: found at the compile, before any probe). A
bake scene runs *every* updater the schedule calls in the bake, in Manim's update order, so no
traced updater ever runs beside a baked call or a `Do`. The default frame clock only: under
`frame_clock="manim"` head 1's refusal stands until that clock's producer of calls is built.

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
instant, between the calls before a boundary's body and those after. A call runs on running
views (`running`): head 1's views of the handle, whose reads are the read source's numbers
(`Builder`). What a call writes is taken from the views' recorded edits as numbers and becomes
the property's working value, which every later read takes.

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
import dis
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
from .updaters import UpdaterRefused, _updater_name, _where, made_at_the_line, pending_calls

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
# entropy when made with no seed (or None).
_SEEDED_BY = {random.Random: "random.Random", np.random.default_rng: "numpy.random.default_rng",
              np.random.RandomState: "numpy.random.RandomState"}
_BIT_GENERATORS = tuple(c for c in (getattr(np.random, n, None) for n in ("PCG64", "PCG64DXSM", "MT19937", "Philox",
                                                                          "SFC64")) if c is not None)


def _keywords(code, offset: int) -> tuple:
    """The keyword names of the call at `offset` of `code` (3.12's KW_NAMES before CALL, 3.13's
    CALL_KW after the names' constant)."""
    prev = None
    for ins in dis.get_instructions(code):
        if ins.offset == offset:
            if ins.opname == "CALL_KW" and prev is not None and prev.opname == "LOAD_CONST":
                return tuple(prev.argval)
            if prev is not None and prev.opname == "KW_NAMES":
                return tuple(prev.argval)
            return ()
        prev = ins
    return ()


@contextlib.contextmanager
def _watching(who):
    """Refuses a generator made with no seed while a baked step runs (`BAKE_UNSEEDED_GENERATOR`),
    at the author's line. A seed passed by keyword counts as a seed, whatever its value."""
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
        name = _SEEDED_BY.get(callee) if isinstance(callee, (type, types.FunctionType, types.BuiltinFunctionType)) \
            else None
        if name is None and isinstance(callee, type) and callee in _BIT_GENERATORS:
            name = f"numpy.random.{callee.__name__}"
        if name is None:
            return None
        if first is not mon.MISSING and first is not None:
            return None
        if first is mon.MISSING and _keywords(code, offset):
            return None
        frame = sys._getframe(1)
        while frame is not None and not _author_frame(frame):
            frame = frame.f_back
        site = (frame.f_code.co_filename, frame.f_lineno) if frame is not None else ("<unknown>", 0)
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


_PLANS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()  # compiler -> _Plan


def plan(compiler, handles, cause=None) -> bool:
    """The plan phase for a bake scene: True where the scene bakes (a `Do` beside an updater,
    `cause` an updater the admission refused, or a test's `forced`), after which the tracer
    plans nothing. A `Do` in a scene with no updater is refused here."""
    from .do import Do
    from .updaters import _LOG, _UpdaterItem

    _PLANS.pop(compiler, None)
    dos = [it for it in compiler.items if isinstance(it, Do)]
    items = [it for it in compiler.items if isinstance(it, _UpdaterItem)]
    has_updater = bool(items) or any(h.__dict__.get(_LOG) for h in handles)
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
    _begin(compiler, handles, items, dos, cause)
    return True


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
    scene = compiler.s
    recording = getattr(_RECORDING, "scene", None) is scene
    samples = None if recording else _SAMPLES.pop(scene, None)
    if not recording and samples is None:
        raise _diagnostic("BAKE_NEEDS_RUNNER", f"the scene {_stem(scene)} has a Python stepped bake ({_why(cause, dos)}), "
                          "which needs two builder runs, and this compile was given no samples.")
    if not manim:  # the solver's frames, whatever the order route; never a windows answer (none is read
        compiler.require_solve()  # under Manim's clock, whose frames are its arithmetic: `_frames`)
    p = _Plan(sched, runs, dos, list(handles), samples, recording, cause)
    p.nodes, p.by_index = _node_index(compiler, handles)
    _PLANS[compiler] = p
    if samples is not None:
        from .updaters import _declare_stepped

        for t in samples.tracks:
            if not 0 <= t.node < len(p.by_index):
                raise RuntimeError(f"internal: a bake's track names node {t.node}, and this compile has "
                                   f"{len(p.by_index)}")
            _declare_stepped(compiler, p.by_index[t.node], t.prop)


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
    """`cls` with every attribute the author's code reads or sets on an instance taken from or
    put on that instance's view in the call running: a handle the step reaches by any path
    (a helper's attribute, a closure, a global) is its view there, as the argument is."""
    got = _REDIRECTS.get(cls)
    if got is not None:
        return got
    from .updaters import _internal

    def __getattribute__(self, name):
        fam = getattr(_CALL, "family", None)
        if fam is not None and name not in ("__class__", "__dict__"):
            f = sys._getframe(1)
            if not _internal(f.f_code.co_filename):
                fam.captured.add(id(self))  # reached by a path other than the argument
                return getattr(fam.view(self), name)
        return super(got, self).__getattribute__(name)

    def __setattr__(self, name, value):
        fam = getattr(_CALL, "family", None)
        if fam is not None:
            f = sys._getframe(1)
            if not _internal(f.f_code.co_filename):
                fam.captured.add(id(self))
                setattr(fam.view(self), name, value)
                return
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
    while stack:
        h = stack.pop()
        if id(h) in seen:
            continue
        seen.add(id(h))
        stack.extend(h.get_family())
        cls = type(h)
        if cls in _ORIGINAL:
            continue
        object.__setattr__(h, "__class__", _redirecting(cls))
        swapped.append((h, cls))
    try:
        yield
    finally:
        for h, cls in swapped:
            object.__setattr__(h, "__class__", cls)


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


def _bake_family():
    from . import updaters

    base = type(updaters._new_family())

    class BakeFamily(base):
        """The views of one baked call: head 1's, made of a handle as it stands as itself."""

        def _make(self, real):
            with _original_class(real):
                v = super()._make(real)
            self.made.append((v, dict(v.__dict__)))
            return v

        def on_node(self, real, site):
            """The author's code reached the node behind a view: a bake records what the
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
            self.captured: set = set()  # ids of the real handles the author's code reached itself

    return BakeFamily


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
        # called with `(id(node), prop) -> node` for what a call wrote, before its values are
        # taken (the loop's refusals that hold whatever the values are)
        self.targets = targets
        self.captured: frozenset = frozenset()

    def call(self, handle, steps, frame: int) -> dict:
        """Runs `steps`, each `(fn, dt)` (`dt` None for an updater that takes none), in order on
        `handle`'s running view, and returns `(id(node), prop) -> (node, components)` for each
        property they wrote."""
        fam = _new_family()
        reads = running.ConcreteReads(self.source)
        who = [None]
        _CALL.family = fam
        try:
            with running.concrete(reads), _guards(lambda: _updater_name(who[0])):
                arg = fam.view(handle)
                for fn, dt in steps:
                    who[0] = fn
                    _STEP.fn = fn
                    if dt is None:
                        fn(arg)
                    else:
                        fn(arg, dt)
        finally:
            _CALL.family = None
            _STEP.fn = None
        self.captured = frozenset(fam.captured)
        if self.targets is not None:
            self.targets({(id(c.node), c.prop): c.node for _, changes in _changes(fam) for c in changes}, who[0])
        return _written(fam, reads, who[0], frame)

    def run_do(self, item) -> None:
        """Runs `item`'s callable (a `Do`) with reads served as a step's; it may change Python
        state only (a handle's base is refused, as after the timeline)."""
        fam = _new_family()
        reads = running.ConcreteReads(self.source)
        _CALL.family = fam
        try:
            with running.concrete(reads), _guards(lambda: item._text()):
                item.fn(*item.args, **item.kwargs)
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


def _changes(fam) -> list:
    from .updaters import _changes_of

    return _changes_of(fam, fam.builder)


def _written(fam, reads, fn, frame: int) -> dict:
    out = {}
    for v, changes in _changes(fam):
        for c in changes:
            node = c.node
            s = reads.prop(node, c.prop)
            n = node._prop(c.prop).components
            if s is None:  # varies: the step's previous value is the traced read
                s = tuple(node.read(c.prop, i) for i in range(n))
            out[(id(node), c.prop)] = (node, _value(c, s, fn, node, frame))
    _write_back(fam)
    return out


def _value(c, s, fn, node, frame: int) -> tuple:
    """A change's value at the end of the call, as numbers: its target where it tweens to
    numbers (`updaters.Write.step`), else its value at progress 1 from `s`."""
    tween = c.tween
    vals = None
    if tween is not None and not isinstance(tween[1], running.Expr):
        target = tween[1]
        flat = np.ravel(np.asarray(target, dtype=object))
        if all(isinstance(x, (float, int, np.floating, np.integer)) and not isinstance(x, bool) for x in flat):
            vals = tuple(float(x) for x in flat)
    if vals is None:
        vals = tuple(c.value(1.0, tuple(s)))
    out = []
    for k, x in enumerate(vals):
        if running.varies(x):
            site = _site(fn)
            raise _diagnostic("TIME_VARYING_READ",
                              f"{_updater_name(fn)} writes {c.prop} of {_node_text(node)} from a value that varies "
                              f"with time ({x._shown()}): a value a clip other than the bake writes before or within "
                              "its window. Set the property outright in the step, from the step's own state.", site)
        out.append(float(x))
    return tuple(out)


def _site(fn):
    from .updaters import _site_of

    return _site_of(fn) if fn is not None else None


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

    saved = [(Mobject, "__init__"), (Mobject, "copy"), (Mobject, "add"), (Mobject, "add_to_back"),
             (Mobject, "remove"), (Scene, "add"), (Scene, "remove"), (Item, "__init__")]
    real = {(c, n): c.__dict__[n] for c, n in saved}

    def refuse(what):
        site = _author_site()
        raise _diagnostic("BAKE_MAKES_MOBJECT",
                          f"{who()} at {_where(site) if site else 'an unknown line'} {what} while it steps; a package "
                          "has a fixed set of nodes.", site)

    def made(self, *args, **kwargs):
        refuse(f"makes a {type(self).__name__}")

    def copied(self, *args, **kwargs):
        refuse(f"makes a copy of {type(self).__name__}")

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

    A._membership = view_membership
    Mobject.__init__, Mobject.copy = made, copied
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


class _Working:
    """The loop's working values (`running.Source`): each property a bake wrote, as numbers,
    else its base where no clip other than the bake writes it at or before the frame; None
    (it varies with time) otherwise."""

    def __init__(self, compiler):
        self.compiler = compiler
        self.values: dict = {}  # (id(node), prop) -> components
        self.frame = 0
        self._first: dict = {}  # (id(node), prop) -> the first frame a clip other than the bake writes it

    def read(self, node, prop: str):
        key = (id(node), prop)
        got = self.values.get(key)
        if got is not None:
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

    def _first_clip(self, node, prop: str) -> float:
        key = (id(node), prop)
        got = self._first.get(key)
        if got is None:
            got = math.inf
            for c in node.clips(prop):
                got = min(got, _frames(self.compiler, c.interval, _clip_text(c, node))[0])
            self._first[key] = got
        return got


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

    def run(self) -> Samples:
        p, sched = self.p, self.p.sched
        index = self.index = {id(r): i for i, r in enumerate(p.runs)}
        self.frames = [sched.frames(r) for r in p.runs]
        self.held = {i: self._held(r) for i, r in enumerate(p.runs)}
        self.plays = self._plays()
        dos = {}
        for d in p.dos:
            dos.setdefault(_frames(self.compiler, d, f"{d._text()} at {_where(d.site)}")[0], []).append(d)
        last = max([f1 for _, f1 in self.frames] + list(dos), default=0)
        fam = [x for h in p.handles for x in h.get_family()]
        self.pending = {id(x): list(pending_calls(x)) for x in fam if pending_calls(x)}
        self.made_at_line = {id(x): [fn for _, fn in made_at_the_line(x)] for x in fam if made_at_the_line(x)}
        with _redirected(p.handles):
            for k in range(last + 1):
                self.working.frame = k
                calls = [rc for rc in sched.frame_calls(k) if self._due(rc[1])]
                cut = next((j for j, (_, c) in enumerate(calls)
                            if c.side == "after" or c.phase == "first_frame"), len(calls))
                self._calls(calls[:cut], index, k)
                for d in dos.get(k, ()):
                    self.builder.run_do(d)
                self._calls(calls[cut:], index, k)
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

    def _calls(self, calls, index, k) -> None:
        j = 0
        while j < len(calls):
            run, c = calls[j]
            group = [c]
            while j + len(group) < len(calls) and calls[j + len(group)][0] is run \
                    and calls[j + len(group)][1].bound is c.bound:
                group.append(calls[j + len(group)][1])
            j += len(group)
            fns = {key: fn for key, fn, _ in run.entries}
            steps = [(fns[g.key], g.dt) for g in group]
            if c.bound is not run.handle:
                raise UpdaterRefused(f"{_updater_name(steps[0][0])} is called on a live copy of {run.handle!r}, "
                                     "which a bake does not draw yet: the copies' writes reach the picture through "
                                     "the live rule, not built yet.")
            self.current = (run, k)
            writes = self.builder.call(run.handle, steps, k)
            self._refuse_held(run, k)  # also where the call wrote nothing
            for key, (node, value) in writes.items():
                pending = self.overlaps.get(key)
                if pending is not None and k >= pending[0]:
                    raise pending[1]
                self._check_finite(steps[-1][0], node, key[1], value, k)
                if id(node) not in self.p.nodes:
                    raise UpdaterRefused(f"{_updater_name(steps[0][0])} writes {key[1]} of {_node_text(node)}, a node "
                                         "on no tree the compile writes, so nothing draws it.")
                if key not in self.working.values:
                    self._first_write(node, key, k, steps[0][0], self.frames[index[id(run)]])
                self.working.values[key] = value
                self.writers.setdefault(key, set()).add(index[id(run)])
                self.sites[key] = _site(steps[-1][0])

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

    def _check_finite(self, fn, node, prop, value, k) -> None:
        prev = self.working.values.get((id(node), prop))
        for c, x in enumerate(value):
            before = prev[c] if prev is not None else None
            if math.isfinite(x) and (before is None or math.isfinite(x - before)):
                continue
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

    def _targets(self, targets, fn) -> None:
        run, k = self.current
        self._refuse_live_object(targets, run, fn, k)
        self._refuse_held(run, k)

    def _refuse_held(self, run, k: int) -> None:
        held = self.held[self.index[id(run)]]
        if held is not None and k >= held[0]:
            raise held[1]

    def _refuse_live_object(self, targets, run, fn, k: int) -> None:
        """A write by a baked call, at frame `k`, of a node a play animates over frames that hold
        `k`, made by a path other than the call's argument (the real object through a captured
        name, or another object's node): Manim's play rewrites the object from its copies in
        that frame, so the release draws the play's value, not the write. Refused by name,
        facts only (`BAKE_LIVE_OBJECT_WRITE`); a write that reaches the play's copies through
        the argument is not this refusal's (the hold's, while the bake draws no copies)."""
        if not self.plays or not targets:
            return
        own = {id(x.node) for x in run.handle.get_family() if getattr(x, "node", None) is not None
               and id(x) not in self.builder.captured}
        for (nid, prop), node in targets.items():
            if self._argument_reaches(node, own):
                continue
            for a, b, it, ids in self.plays:
                if a <= k <= b and nid in ids:
                    from .updaters import _play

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
        fam = {id(x.node) for x in run.handle.get_family() if getattr(x, "node", None) is not None}
        n = node
        while n is not None:
            if id(n) in fam:
                return "the real object, not its argument"
            n = n.parent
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
        f0, f1 = sched.frames(a)[0], sched.frames(b)[1]
        if (f0, f1) != tuple(t.frames):
            raise UpdaterRefused(f"the samples of {t.prop} of node {t.node} were recorded over frames {t.frames[0]} to "
                                 f"{t.frames[1]}, and this compile solves {f0} to {f1}: the two runs of the script "
                                 "differ.")
        node = p.by_index[t.node]
        fn = a.entries[0][1]
        site = t.site
        iv = _span(compiler, sched.clock, a.start, b.end, fn)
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
