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

**What a step reads** (`_Working`): what a bake wrote, as numbers; a base that is a number;
and, where a clip other than a bake's animates a property (a tracker a play drives), its
value at the frame being stepped as the package built without the bakes evaluates it
(`record`'s third compile, `_Evaluation`), served only where that value's reach holds
nothing a bake writes and the call's place in the frame fixes which value it is
(`_Working.serve`); each served value is in the samples (`Served`) and checked against the
finished package (`verify`). Every other read of a value that varies is refused by name
(`BAKE_ANIMATED_READ`).

**The interim form of the hand-over:** the registry here (`provide`) passes samples within
one process, keyed weakly by the scene object. The runner's two builder runs, which pass them
between two processes, replace it."""

from __future__ import annotations

import contextlib
import dataclasses
import hashlib
import json
import math
import os
import random
import sys
import threading
import types
import weakref
from itertools import accumulate as _accumulate
from itertools import chain as _chain_iterables
from pathlib import Path
from dataclasses import dataclass, field

import numpy as np

from . import entropy, running
from .schedule import AFTER_LOOP, BODY_RESUME, CALL_UPDATER, FINISH_RESUME, FIRST_FRAME, FRAME, WAIT_ENTRY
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
class Served:
    """One value the loop gave a step as a number (`_Working.serve`): `prop` of node `node`
    (its position among the package's nodes, the build's preorder of the tree it emits; `key`,
    its key or type, for a refusal), read at frame `frame`
    by a call at `phase` (`schedule.PHASES`, or "do") on `side` ("right": the package's value
    at the start of the frame; "left": just before the frame's instant), which is the value
    the package evaluates at frame `at`."""

    node: int
    key: str
    prop: str
    frame: int
    phase: str
    side: str
    at: int
    value: tuple


@dataclass(frozen=True)
class Samples:
    """What one scene's bakes wrote (`record`), for the compile that plays it (`provide`), and
    the values the loop served its steps (`served`), which `verify` checks against the
    finished package."""

    tracks: tuple
    served: tuple = ()


# scene -> its samples, until the compile that plays them takes them (the interim hand-over)
_SAMPLES: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_RECORDING = threading.local()  # .scene: the scene `record` compiles, whose bakes run; .evaluation: what serves;
# .compiled: the compile without the bakes, completed (`_Compiled`), whose facts every read of the loop is judged by
_PLAIN = threading.local()  # .scene: the scene compiled with its bakes emitting nothing (`_without_bakes`);
# .compiler: that compile's compiler, from its emit phase (`emit`)
_COMPILING = threading.local()  # .open: the `_Holder` of each compile `compiled` runs, innermost last
_FORCED = threading.local()  # .scenes: scenes a test makes bake scenes whatever traces (`forced`)


class _Recorded(BaseException):
    """Carries a recorded scene's samples out of its compile, which builds no package."""

    def __init__(self, samples: Samples):
        super().__init__("internal: a bake's samples leaving the compile that recorded them")
        self.samples = samples


def record(scene) -> Samples:
    """Compiles `scene`, running its bakes in this process, and returns what they wrote and
    the values they were served; the compile builds no package and changes nothing it does
    not roll back. The first builder run's core, and the tests' loop.

    Before the loop, the scene is compiled a third way, with its bakes emitting nothing
    (`_without_bakes`), so that compile reads no Python state a step or a `Do` touched (root
    `I2`'s (6b)); where a step reads a value another clip animates, that wire is built and
    evaluated (`_Evaluation`), once, and the loop serves the value from it (`_Working.serve`).
    This is the interim form of the root `I1` exception for the bake ("as the finished package
    evaluates it, verified at build": `verify`); the stage's read table, under Y, replaces it."""
    compiled = _without_bakes(scene)
    evaluation = _Evaluation(compiled.wire, _stem(scene), compiled.order)
    _RECORDING.scene, _RECORDING.evaluation, _RECORDING.compiled = scene, evaluation, compiled
    try:
        scene.to_wire()
    except _Recorded as r:
        return r.samples
    finally:
        _RECORDING.scene = _RECORDING.evaluation = _RECORDING.compiled = None
        evaluation.close()
    raise UpdaterRefused(f"the scene {_stem(scene)} has no Python stepped bake: every updater traces, or it has none")


def _without_bakes(scene) -> "_Compiled":
    """The scene compiled with every bake emitting nothing (its properties get no clips from
    it), before any step or `Do` runs: the package `record` serves animated values from, as
    the completed compile (`_Compiled`): its wire; the nodes it emits, in the package's order
    (the tree as the compile emits it, after what the compile adds at its end: the trackers
    its reads need, the camera's view group, which takes the root's children under it); and
    the facts of every property it emits, taken before the compile rolls back. A scene that
    does not bake compiles as it always does.

    The compile is a transaction at the hand-over, as a failed one is: what its hand-over
    adopted fresh (a layout container taking the members a posed call names) is let go once
    its results are taken, so the loop's compile adopts them again and its own outcome, a
    refusal included, decides whether they stay (`timeline.scene.Scene._to_wire`, which keeps
    the adoptions of a compile that returns)."""
    from palladion.core import scene as core_scene

    got: list = []
    fresh = [it for it in scene._timeline_items()
             if getattr(it, "_adopt", None) is not None and getattr(it, "_adopted", None) is None]
    undo: list = []  # (item, its undo state) of each fresh adoption, read before the hand-over drops it

    def emitted(core, wire, node_index) -> None:
        if getattr(_PLAIN, "scene", None) is scene and core is getattr(scene, "core", None):
            got[:] = [_Compiled(wire, core, getattr(_PLAIN, "compiler", None))]
            undo[:] = [(it, {k: it.__dict__[k] for k in ("_members_before", "_layout_undo") if k in it.__dict__})
                       for it in fresh if getattr(it, "_adopted", None) is not None]

    _PLAIN.scene, _PLAIN.compiler = scene, None
    core_scene.WRITTEN_CHECKS.append(emitted)
    try:
        wire = scene.to_wire()
    finally:
        _PLAIN.scene = _PLAIN.compiler = None
        core_scene.WRITTEN_CHECKS.remove(emitted)
    for it, state in undo:
        it.__dict__.update(state)
    errors = scene._let_go([it for it, _ in undo])
    if errors:
        raise RuntimeError(f"internal: letting go of what the compile without the bakes adopted raised {errors[0]!r}")
    if not got or got[0].wire != wire:
        raise RuntimeError("internal: the compile without the bakes returned a wire its emit did not write")
    return got[0]


class _Compiled:
    """The compile without the bakes, completed (`_without_bakes`), as the package built from
    its wire depends on it: taken as its wire is written, before the compile rolls back, so
    after everything the compile adds at its end (presence's trackers and their steps, and a
    `visible` that reads them; the freeze's holds; the camera's view group). `wire`; `order`,
    the nodes it emits in the package's order; and of each node it emits, its parent there
    (`parent`) and each property's clips and base (`fact`): what a step's read of that
    property is judged by (`_Working`). Each clip is placed on the frames as the bake places
    one (`_frames`), or, made by the compile after the solve, by the point its start is pinned
    to (`_anchored`); one placed by neither is kept as the refusal that names it. Each is kept
    with its origin, where Manim makes its change among a frame's calls (`CLEANUP`, `BODY`,
    `BEGIN`)."""

    def __init__(self, wire: bytes, core, compiler):
        self.wire = wire
        self.order = _preorder(core.root)
        self._nodes = {id(n): n for n in self.order}
        self._parents = {id(n): n.parent for n in self.order}
        self._bases = {id(n): n.stated_properties() for n in self.order}  # each as stored, by name
        self._placed_clips: dict = {}  # (id(node), prop) -> [(frames, or a clip's refusal to be placed, clip, origin)]
        self._items: dict = {}  # id(clip) -> the timeline item whose write it is (`_clip_item`), or None
        self._facts: dict = {}
        self._animated: set = set()
        self.placed = compiler is not None  # a compile that never reached the bake's emit (no bake) places none
        if compiler is None:
            return
        for n in self.order:
            for c in n.clips():
                frames, origin = _placed(compiler, core, c, n)
                self._placed_clips.setdefault((id(n), c.prop.name), []).append((frames, c, origin))
                self._items[id(c)] = _clip_item(compiler, core, c)
        for (nid, prop), clips in self._placed_clips.items():
            n = self._nodes[nid]
            clips[:] = [(frames, _merged(compiler, c, n, frames), origin) for frames, c, origin in clips]
        self._animated = {nid for nid, _ in self._placed_clips}

    def _holds(self, node) -> bool:
        return self._nodes.get(id(node)) is node

    def fact(self, node, prop: str):
        """`prop` of `node` as the completed compile has it (`_Fact`); None for a node it does not
        emit, or where it placed nothing."""
        if not self.placed or not self._holds(node):
            return None
        key = (id(node), prop)
        got = self._facts.get(key)
        if got is None:
            from palladion.core.nodes import UNSET

            pid = node._prop(prop).pid
            got = self._facts[key] = _fact_of(self._bases[id(node)].get(prop, UNSET[pid]),
                                              tuple(self._placed_clips.get(key, ())))
        return got

    def item(self, clip):
        """The timeline item whose write `clip` (one of `fact`'s) is, else None; None for a merged
        write (`_Merged`), which is several."""
        if isinstance(clip, _Merged):
            return None
        return self._items.get(id(clip))

    def parent(self, node):
        """`node`'s parent in the tree the compile emits (presence and the camera's view group may
        put a node under another than the author's)."""
        return self._parents[id(node)] if self._holds(node) else node.parent

    def varies(self, node) -> bool:
        """Whether a property of `node` has a clip, or a base that is an expression, in the compile."""
        return id(node) in self._animated or any(_varies(v) for v in self._bases[id(node)].values())


# Where Manim makes a clip's change among the calls of the frame it starts at (`_Working._at`):
CLEANUP = "cleanup"  # at a play's end, before its after-loop call: its finish and `clean_up_from_scene`
# (a write the compile pins to the end of an item whose root child has length and ends there:
# a remover's presence step)
BODY = "body"  # among the body's items, after the after-loop call (a set at once, an Add, an item of
# no length)
BEGIN = "begin"  # at a play's begin, after the body (a clip of positive length, or a write pinned to
# the start of an item of positive length: an introducer's presence step)


def _origin(frames) -> str:
    """The origin of a clip the bake places itself (`_frames`): `BEGIN` where it has length,
    else `BODY`; a clip not placed is `BODY` (its refusal is what is read)."""
    return BEGIN if not isinstance(frames, Exception) and frames[0] < frames[1] else BODY


def _placed(compiler, core, c, node):
    """Clip `c`'s first and last frame (`_frames`), else, for an interval the compile made after the
    solve, by the point its start is pinned to (`_anchored`); else the refusal that names it. With
    its origin (`CLEANUP`, `BODY`, `BEGIN`)."""
    text = _clip_text(c, node)
    try:
        frames = _frames(compiler, c.interval, text)
    except UpdaterRefused as e:
        got = _anchored(compiler, core, c.interval, text)
        if got is None:
            return e, BODY
        frames, origin = got
        if _held_constant(c):  # presence's step: one value from its instant on, a set at once there
            return (frames[0], frames[0]), origin
        return frames, origin
    return frames, _origin(frames)


def _clip_item(compiler, core, c):
    """The timeline item whose write clip `c` is: the item whose interval it is (`_item_of`), else,
    for a clip the compile made after the solve (presence's steps), the item whose interval its
    start is pinned to (`_anchored`'s constraint); None where neither is found."""
    from palladion.core import timing as T

    item = _item_of(compiler, c.interval)
    if item is not None:
        return item
    for k in core.constraints():
        a = k.a.target
        if k.b.target is c.interval and k.b.kind == 1 and isinstance(a, T.Interval) and a is not c.interval:
            got = _item_of(compiler, a)
            if got is not None:
                return got
    return None


def _held_constant(c) -> bool:
    """Whether clip `c` is a tween from a number to the same number (one value over its span)."""
    if c.kind != "tween" or _varies(c.start) or _varies(c.end) or c.expr:
        return False
    try:
        return tuple(np.ravel(np.asarray(c.start, dtype=float))) == tuple(np.ravel(np.asarray(c.end, dtype=float)))
    except (TypeError, ValueError):
        return False


def _anchored(compiler, core, iv, text):
    """The first and last frame of `iv`, an interval of a fixed whole number of frames whose start
    the compile pins at a fixed offset of whole frames to the start or end of an interval the
    bake places (presence's steps, at their item's edge), and its origin: `CLEANUP` pinned to
    the end of an item whose root child has length and ends there (Manim's finish and
    `clean_up_from_scene`, before the play's after-loop call), `BEGIN` pinned to the start of
    an interval of length, `BODY` otherwise; None for any other."""
    from palladion.core import timing as T

    f = core.frame
    if not iv.min == iv.preferred == iv.max or iv.preferred % f:
        return None
    for k in core.constraints():
        if k.b.target is not iv or k.b.kind != 1 or k.lo != k.hi or k.lo % f:
            continue
        a = k.a.target
        if not isinstance(a, T.Interval) or a is iv or k.a.kind not in (1, 2):
            continue
        try:
            span = _frames(compiler, a, text)
        except UpdaterRefused:
            return None
        at = (span[0] if k.a.kind == 1 else span[1]) + k.lo // f
        return (at, at + iv.preferred // f), _edge_origin(compiler, a, k.a.kind == 1, span, at, text)
    return None


def _edge_origin(compiler, a, start: bool, span, at: int, text) -> str:
    """The origin of a write pinned at frame `at` to the start (`start`) or end of interval `a`,
    whose frames are `span` (`_anchored`)."""
    if start and at == span[0] < span[1]:
        return BEGIN
    if not start and at == span[1]:
        child = _root_span(compiler, a, text)
        if child is not None and child[0] < child[1] == at:
            return CLEANUP
    return BODY


# The writes Manim CE 0.20.1 makes in turn at one frame (`_Working._instant`): a play's end, each
# animation's `finish()` and then its `clean_up_from_scene`, in the play's order (`Scene.play_internal`,
# scene/scene.py:1376-1378), before its after-loop `update_mobjects(0)` (1379-1380); then the body (the
# script's own `add`/`remove`, in its order); then the next play's begin (`Scene.compile_animation_data`:
# `add_mobjects_from_animations`, scene.py:1308, then `begin_animations`, 1327-1331). A call between
# them at an instant where they write what it reads more than once is served nowhere (C3's ruling).
_RANK = {CLEANUP: 0, BODY: 1, BEGIN: 2}
_WHERE = {CLEANUP: "the clean-up's", BODY: "the body's", BEGIN: "the begin's"}


def _served_play(item) -> bool:
    """Whether a scene with a baked updater could play `item` (the route back from Phase 1's
    refusal, `_refuse_beside_animation`, which no scene passes with a play: nothing in the build
    calls this): only where one release record, what Manim CE 0.20.1 played or called as
    it ran a golden's row (`_records`), has `item`'s whole form (`_form`: its class, its subject and
    members, its rate and every parameter; a container's members each whole), generalised only as
    `_GENERALISED` declares. A pairing no single row ran stays off."""
    return _admitting(item) is not None


# The goldens whose rows' `plays` are the records: what the release played and called as it ran each
# row, read off its own objects (tests/parity/generators/_ce_plays.py); a `.json` golden's cases by
# name. A test checks that each test comparing this build's reads with a row's values reads one of
# these files.
_RECORD_FILES = ("m1b_served_release_rows.jsonl", "m1b_served_release_edges.jsonl",
                 "m1b_served_release_fade_apart.jsonl", "m1b_served_release_fade_in.jsonl",
                 "m1b_served_release_fade_smooth.jsonl", "m1b_served_release_replacement.jsonl",
                 "m1b_served_release_set_at_once.jsonl", "m1b_served_release_tms_length.jsonl",
                 "m1b_cloud.jsonl", "m1b_cloud_wait065.jsonl", "m1b_release_holds.jsonl",
                 "m1b_release_at_once.jsonl", "updater_calls.json")
_GOLDENS = Path(__file__).resolve().parents[3] / "tests" / "parity" / "goldens"

# The values a record's form stands for beyond its own (C3's ruling), each with its reason, and
# nothing else; m1b_served_release_edges.jsonl's rows prove each value range at its edges:
_GENERALISED = {
    "run_time": "a play's run time: any fixed positive one, since what a read sees at each frame is judged "
                "per instant (`_Working._at`)",
    "shift": "an `.animate.shift`'s vector: any three finite numbers, the same translation scaled",
    "set_value": "a tracker's target (`.animate.set_value`, or a set at once): any finite number, since the "
                 "ramp is the same function of the play's alpha for every target, judged per instant (the "
                 "edges: 0, -3 and 1e6)",
    "set_fill": "an `.animate.set_fill`'s opacity: any number in [0, 1] (the edges: 0 and 1)",
}
# (a container's form, its members' with it, is never generalised: a group's run time retimes its
# members, which no row proves)


def _names() -> dict:
    """Manim CE 0.20.1's names in the records -> this build's objects, one to one, by identity (C3's
    ruling). A play's class; a call outside any play, as this build writes it (`_call_form`); a
    subject's class and each member's; a rate function; an `.animate`'s method, as the subject's
    class resolves it. A test checks that each name is one a record uses and each object resolves."""
    got = _RELEASE.get("names")
    if got is not None:
        return got
    from palladion import Dot, Square, VGroup
    from palladion import rate
    from palladion.animation.add import Add
    from palladion.animation.creation import Create
    from palladion.animation.fading import FadeIn, FadeOut
    from palladion.animation.indication import Indicate
    from palladion.geometry.line import Line
    from palladion.geometry.polygram import Triangle
    from palladion.mobject.animate import AnimationBuilder
    from palladion.mobject.tracker import ValueTracker
    from palladion.timeline.animation import Wait
    from palladion.timeline.composition import AnimationGroup

    got = _RELEASE["names"] = {
        "play": {"FadeOut": FadeOut, "FadeIn": FadeIn, "_MethodAnimation": AnimationBuilder, "Create": Create,
                 "Add": Add, "AnimationGroup": AnimationGroup, "Wait": Wait, "Indicate": Indicate},
        "call": {"Scene.add": Add, "ValueTracker.set_value": ValueTracker.set_value, "Mobject.set_x": Dot.set_x,
                 "Mobject.move_to": Dot.move_to, "VMobject.set_fill": Dot.set_fill},
        "class": {"Dot": Dot, "Square": Square, "VGroup": VGroup, "ValueTracker": ValueTracker, "Line": Line,
                  "Triangle": Triangle},
        "rate": {"linear": rate.linear, "smooth": rate.smooth, "there_and_back": rate.there_and_back},
        "method": {"set_value": ValueTracker.set_value, "set_fill": Square.set_fill, "shift": Dot.shift}}
    return got


def _ce_name(kind: str, obj):
    """The record name `_names()` gives `obj` among `kind`, by identity; else None."""
    return next((n for n, o in _names()[kind].items() if o is obj), None)


def _admitting(item, records=None):
    """`(file, row, record)` of the record whose form `item`'s equals (each generalised); else None.
    `records`: those to judge by, `_records()` by default."""
    form = _form(item)
    if form is None:
        return None
    key = _general(form)
    if records is None:
        return _record_keys().get(key)
    return next((r for r in records if _general(r[2]) == key), None)


def _records() -> tuple:
    """`(file, row, record)` for every record of `_RECORD_FILES`, in their order: a `.jsonl`
    golden's lines after its provenance line, by scene; a `.json` golden's cases, by name."""
    got = _RELEASE.get("all")
    if got is None:
        out = []
        for f in _RECORD_FILES:
            text = (_GOLDENS / f).read_text(encoding="utf-8")
            if f.endswith(".json"):
                rows = [(c["name"], c) for c in json.loads(text)["cases"]]
            else:
                rows = [(r.get("scene", "counts"), r) for r in map(json.loads, text.splitlines()[1:])]
            out.extend((f, name, rec) for name, row in rows for rec in row.get("plays", ()))
        got = _RELEASE["all"] = tuple(out)
    return got


def _record_keys() -> dict:
    got = _RELEASE.get("keys")
    if got is None:
        got = {}
        for r in _records():
            got.setdefault(_general(r[2]), r)
        _RELEASE["keys"] = got
    return got


_RELEASE: dict = {}


def _form(item):
    """`item` in its records' terms (tests/parity/generators/_ce_plays.py's), each name through
    `_names()`; None where it has none (a class, rate or method the table does not name, a run time
    that is not fixed, or a parameter that cannot be read). A container's subject is its `group`
    (Manim's, given; a group Manim makes of the members' objects is no record's) and its form holds
    each member's (`members`); a `Wait`'s subject is the empty `Mobject` Manim's makes for it."""
    from palladion.mobject.animate import AnimationBuilder
    from palladion.timeline.animation import Wait
    from palladion.timeline.composition import AnimationGroup

    p = _parameters(item)
    if p is None or p["flags"] is None:
        return None
    if type(item) is Wait:
        if item.frozen_frame is not None:  # a parameter no record holds
            return None
        subjects = [["Mobject", []]]
    elif isinstance(item, AnimationGroup):
        subjects = [None if item.group is None else _named_shape(_shape(item.group))]
    else:
        subjects = [_named_shape(s) for s in p["subject"]]
    if any(s is None for s in subjects):
        return None
    call = _call_form(item, p, subjects)
    if call is not None:
        return call
    play, rate, length = _ce_name("play", type(item)), _ce_name("rate", p["rate_func"]), p["run_time"]
    if play is None or rate is None or not (isinstance(length, tuple) and len(length) == 2 and length[0] == "fixed"):
        return None
    d = {"play": play, "subjects": subjects, "run_time": _json(length[1]), "rate_func": rate,
         "lag_ratio": _json(p["lag_ratio"]), "reverse_rate_function": _json(p["reverse_rate_function"]),
         "suspend_mobject_updating": _json(p["suspend_mobject_updating"]), "introducer": bool(p["flags"][0]),
         "remover": bool(p["flags"][1])}
    if play == "Add":  # Manim's Add keeps the base suspend_mobject_updating (True), which its empty begin never acts
        d["suspend_mobject_updating"] = True  # on; this build's sets False, which nothing acts on either (add.py)
    if "shift" in p:  # a fade's own: Manim keeps no shift as the origin, and a target position as a point target
        d.update(shift=[0.0, 0.0, 0.0] if p["shift"] is None else _json(p["shift"]),
                 point_target=p["target_position"] is not None, scale=_json(p["scale"]))
    if "scale_factor" in p:  # Indicate's own (played backwards: a parameter no record holds)
        if p["backwards"]:
            return None
        d.update(scale_factor=_json(p["scale_factor"]), color=p["color"])
    if type(item) is AnimationBuilder:
        methods = []
        for (name, _, _), (args, kw) in zip(item._calls, p["calls"], strict=True):
            if _ce_name("method", getattr(type(item.mobject), name, None)) != name:
                return None
            methods.append([name, _json(list(args)), _json(dict(kw))])
        d["methods"] = methods
    if isinstance(item, AnimationGroup):
        members = [_form(a) for a in item.animations]
        if any(m is None for m in members):
            return None
        d["members"] = members
    return d


def _call_form(item, p: dict, subjects: list):
    """The form of a record's call outside any play (`_names()`' calls) where `item` is how this
    build writes it: `Add` (Manim's `Scene.add`), or one `.animate(run_time=0).<method>` whose
    method the subject's class resolves to a call the table names (Manim's same method called at
    once: `ValueTracker.set_value`, `Mobject.set_x`...), each with every other parameter its class's
    own when nothing is given (`_references`); else None. The arguments are the call's as given,
    so a record holds them as given too."""
    from palladion.animation.add import Add
    from palladion.mobject.animate import AnimationBuilder

    ref = _references()
    if type(item) is Add:
        if _same_parameters({k: v for k, v in p.items() if k != "subject"}, ref["Scene.add"]):
            return {"call": "Scene.add", "subjects": subjects}
        return None
    if type(item) is AnimationBuilder and len(item._calls) == 1:
        method = item._calls[0][0]
        call = _ce_name("call", getattr(type(item.mobject), method, None))
        if call is not None and call.rpartition(".")[2] == method and _same_parameters(
                {k: v for k, v in p.items() if k not in ("subject", "calls")}, ref["at once"]):
            args, kw = p["calls"][0]
            return {"call": call, "subjects": subjects, "args": _json(list(args)), "kwargs": _json(dict(kw))}
    return None


def _same_parameters(p: dict, ref: dict) -> bool:
    """Whether parameters `p` are `ref`'s: the same names, a function (a rate) the same object, and
    every other value the same as a record holds it (`_json`: a bool is not a number)."""
    return p.keys() == ref.keys() and all(
        p[k] is ref[k] if callable(ref[k]) else _json(p[k]) == _json(ref[k]) for k in ref)


def _references() -> dict:
    """The parameters (but the subject and the calls) of this build's `Add` and of its
    `.animate(run_time=0)` (one method's, which are every method's), each with nothing else given:
    read off objects built here, in a context of their own (no scene's, no call's), each class's
    original constructor in place of any defaults a script set (`set_default`, `_originals`), not
    listed by hand. A test pins them."""
    got = _RELEASE.get("references")
    if got is None:
        import contextvars

        def build():
            from palladion import Dot
            from palladion.animation.add import Add
            from palladion.mobject.tracker import ValueTracker

            with _originals():
                add = _parameters(Add(Dot()))
                at_once = _parameters(ValueTracker(0.0).animate(run_time=0).set_value(0.0))
            return {"Scene.add": {k: v for k, v in add.items() if k != "subject"},
                    "at once": {k: v for k, v in at_once.items() if k not in ("subject", "calls")}}

        got = _RELEASE["references"] = contextvars.Context().run(build)
    return got


@contextlib.contextmanager
def _originals():
    """Every animation and object class's original constructor (Manim's `set_default`'s
    `_original__init__`) in place while it is open, each class's own `__init__` as it was after."""
    from palladion.mobject.handle import Mobject
    from palladion.timeline.animation import Animation

    classes, stack = [], [Animation, Mobject]
    while stack:
        c = stack.pop()
        if c not in classes:
            classes.append(c)
            stack.extend(c.__subclasses__())
    missing = object()
    was = [(c, c.__dict__.get("__init__", missing)) for c in classes if "_original__init__" in c.__dict__]
    try:
        for c, _ in was:
            c.__init__ = c.__dict__["_original__init__"]
        yield
    finally:
        for c, init in was:
            if init is missing:
                del c.__init__
            else:
                c.__init__ = init


def _named_shape(shape):
    """A `_shape` in the records' terms: `[class name, [members...]]`; None where a class has no name."""
    name = _ce_name("class", shape[0])
    members = [_named_shape(m) for m in shape[1]]
    return None if name is None or any(m is None for m in members) else [name, members]


def _json(v):
    """`v` as a record holds it (tests/parity/generators/_ce_plays.py's `value`): numbers as floats,
    vectors and sequences as lists, an expression bound at Constant (the IR's binding time: no time,
    read or runtime-input leaf, nor a parameter or loop leaf) as the number it folds to, and anything
    else (an expression bound later among them) by its type's name, so that it equals no record.
    Judged before anything converts it: converting an expression bound later asks for its value at
    build."""
    import numbers

    from palladion.expr import Expr

    if v is None or isinstance(v, str):
        return v
    if isinstance(v, Expr):
        if v.has_time or v.has_runtime_input or v.has_param or v.has_loop:
            return {"opaque": "Expr"}
        return _json(float(v))
    if isinstance(v, (bool, np.bool_)):
        return bool(v)
    if isinstance(v, numbers.Real):
        return float(v)
    if isinstance(v, np.ndarray) and v.dtype.kind in "biufO":  # a 0-d array is its one value, as float() takes it
        return _json(v.item()) if v.ndim == 0 else [_json(x) for x in v.tolist()]
    if isinstance(v, (list, tuple)):
        return [_json(x) for x in v]
    if isinstance(v, dict):
        return {str(k): _json(x) for k, x in sorted(v.items())}
    return {"opaque": type(v).__name__}


def _general(form: dict) -> str:
    """`form` with each value `_GENERALISED` declares put as its range, as one comparable string; a
    container's whole, as it is."""
    f = dict(form)
    if "members" in f:
        return json.dumps(f, sort_keys=True)
    rt = f.get("run_time")
    if type(rt) is float and math.isfinite(rt) and rt > 0:
        f["run_time"] = _GENERALISED["run_time"]
    if "methods" in f:
        f["methods"] = [_general_method(*m) for m in f["methods"]]
    if f.get("call") == "ValueTracker.set_value":
        _, f["args"], f["kwargs"] = _general_method("set_value", f["args"], f["kwargs"])
    return json.dumps(f, sort_keys=True)


def _general_method(name: str, args: list, kw: dict) -> list:
    finite = lambda x: type(x) is float and math.isfinite(x)  # noqa: E731
    if name == "shift" and not kw and len(args) == 1 and isinstance(args[0], list) and len(args[0]) == 3 and \
            all(finite(c) for c in args[0]):
        return [name, [_GENERALISED["shift"]], kw]
    if name == "set_value" and not kw and len(args) == 1 and finite(args[0]):
        return [name, [_GENERALISED["set_value"]], kw]
    if name == "set_fill" and not args and set(kw) == {"opacity"} and finite(kw["opacity"]) and \
            0 <= kw["opacity"] <= 1:
        return [name, args, {"opacity": _GENERALISED["set_fill"]}]
    return [name, args, kw]


def _parameters(item):
    """Every parameter of `item` that can change what it draws, by name: Manim's base keywords,
    the fade's own, Indicate's own, and for `.animate` each method's arguments as a tuple of
    `(args, kwargs)` (`calls`); None where one cannot be read. A test checks that every keyword the named
    classes take is one of these."""
    from palladion.animation.indication import Indicate
    from palladion.mobject.animate import AnimationBuilder

    try:
        out = {"run_time": item.length, "rate_func": item.rate_func, "lag_ratio": item.lag_ratio,
               "suspend_mobject_updating": item.suspend_mobject_updating, "flags": _flags(item),
               "reverse_rate_function": getattr(item, "reverse_rate_function", False),
               "subject": tuple(_shape(m) for m in item.mobjects)}
        if type(item) is AnimationBuilder:
            out["calls"] = tuple((tuple(a), tuple(sorted(kw.items()))) for _, a, kw in item._calls)
        elif hasattr(item, "shift_vector"):  # a fade's own
            out.update(shift=item.shift_vector, target_position=item.target_position, scale=item.scale_factor)
        elif isinstance(item, Indicate):  # its own: the scale and the colour, by its hex code as Manim writes it
            from palladion.theme.colors import ManimColor

            out.update(scale_factor=item.scale_factor, color=ManimColor(item.color).to_hex(), backwards=item.backwards)
    except Exception:  # a parameter that cannot be read is not one a record has
        return None
    return out


def _shape(h):
    """A subject as its records name it: its class, by identity, and each member's shape in turn
    (read from `_submobjects`, which makes no view: this can run inside a call)."""
    return (type(h), tuple(_shape(m) for m in h._submobjects))


def _flags(item):
    """Manim's `(is_introducer, is_remover)` for `item` (`manim_flags`), a part of its form: a fade
    made a remover (`FadeIn(a, remover=True)`) is not the fade its record ran. None where they
    cannot be asked."""
    from palladion.timeline.animation import manim_flags

    try:
        return manim_flags(item)
    except Exception:  # an item whose subject cannot be asked has no form
        return None


def _refuse_beside_animation(compiler, handles, whole: bool = True, dos=(), cause=None) -> None:
    """Main's ruling for Phase 1, on the bake's own path (`_begin`; a scene the tracer takes
    never reaches it): an updater run in Python builds only beside what main already builds
    beside it, less any play, `Add` or remove. A bake scene (every updater runs in Python
    there, where one does or where a `Do` runs beside them) is refused by name at its first
    timeline item that is not a wait, a hold, a `Do`, an updater's own item or the timeline's
    grouping (`_not_a_play`), whatever its updaters read (`BAKE_UPDATER_BESIDE_ANIMATION`),
    with why the scene bakes (`_why`: the admission's facts, else its `Do`). A member of an
    animation group is named by its group. Not `whole`: a compile that builds no package (no
    samples), which refuses as on main (`BAKE_NEEDS_RUNNER`).

    The release records and their admission (`_served_play`), and the served reads, are kept
    behind this refusal and off (`_SERVING`) as the route back; nothing here reaches them."""
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline.composition import AnimationGroup

    from .updaters import _play

    if not whole:
        return

    def named(it) -> bool:
        place = compiler.places.get(id(it))
        return place is None or not isinstance(place.parent, AnimationGroup)  # a member: its group is named

    items = [*compiler.items, *compiler.__dict__.get("_wrappers", ())]
    it = next((x for x in items if not _not_a_play(x) and named(x)), None)
    if it is None:
        return
    played = f"the scene plays {_play(it)} at {_where(it.site)}"
    # under Manim's frame clock a traced updater is refused in its turn (`_check_frame_clock`): no way out by tracing
    traced = None if dos or compiler.frame_clock == "manim" else _trace_remedy(cause)
    if traced is not None:  # every updater that does not trace meets a read it can keep an expression (C3's split)
        raise _diagnostic("BAKE_UPDATER_BESIDE_ANIMATION", f"the scene runs its updaters in Python, since an updater "
                          f"does not trace; and {played}. {traced}", (cause.file, cause.line))
    if cause is None and not dos:  # a test's `forced`: the updater the scene attaches
        who = _an_attached_updater(compiler, handles)
        why = (f"{_who_at(lambda: _updater_name(who[0]), who[1])} runs in Python" if who is not None
               else "an updater runs in Python")
        site = who[1] if who is not None else None
    else:
        why = f"the scene runs its updaters in Python, since {_why(cause, dos)}"
        site = ((cause.file, cause.line) if isinstance(cause, DiagnosticError) and cause.file is not None
                else dos[0].site if cause is None else None)
    raise _diagnostic("BAKE_UPDATER_BESIDE_ANIMATION", f"{why}; and {played}. {_NO_FORM_BESIDE}", site)


_NO_FORM_BESIDE = ("No form of this builds yet: an updater run in Python is not yet given what an animation, an Add "
                   "or a Remove changes.")


def _trace_remedy(cause) -> str | None:
    """BAKE_UPDATER_BESIDE_ANIMATION's remedy where the scene bakes only because updaters read a value as a Python
    number (root I1's refusal of the read: no updater keeps Python state, fails another clause, or bakes for a `Do`):
    make them trace, naming the first such read and the tracer's own way to keep it an expression. Followed, the
    scene no longer bakes, and a play beside traced updaters builds. None for any other cause."""
    from palladion.expr import _ESCAPES
    from palladion.ir.diagnostics import DiagnosticError

    reads = {"TIME_VARYING_READ", "RUNTIME_INPUT_READ", *_ESCAPES}

    def a_read(e) -> bool:
        return isinstance(e, DiagnosticError) and e.code in reads and e.file is not None

    if not a_read(cause) or not all(a_read(e) for e in getattr(cause, "read_alone", [cause])):
        return None
    body = str(cause).partition(f"{cause.code}: ")[2].rpartition(" Fix: ")[0]
    read, sep, hint = body.partition("): ")
    if not sep:
        return None
    return (f"Make the updaters trace; the first read that does not is {read}) at "
            f"{os.path.basename(cause.file)}:{cause.line}: {hint}")


def _refuse_unrecorded(compiler, handles, whole: bool = True) -> None:
    """The route back from `_refuse_beside_animation` (nothing in the build calls this; the
    served tests put it in that one's place, with `_SERVING` on): C3's whole-scene rule. In a
    scene that attaches an updater run in Python (all of them are, where one is), every play is
    one a release record ran whole (`_served_play`; a container with its own parameters and its
    members whole, which stand for their members), or the whole scene is refused by name,
    whatever its updaters read: a play that morphs an object (`BAKE_UPDATER_BESIDE_MORPH`,
    wherever it is), any other (`BAKE_UPDATER_BESIDE_UNRECORDED_PLAY`). A wait and a play with no
    subject are exempt. The records, this build's reference forms and what the plays touch
    (`_touching`) are read here first, before any call runs. Not `whole`: a compile that builds
    no package (no samples: `BAKE_NEEDS_RUNNER`), where only a morph refuses."""
    from palladion.timeline.composition import AnimationGroup

    from .updaters import _play

    _record_keys(), _references(), _touching(compiler)
    plays = [it for it in [*compiler.items, *compiler.__dict__.get("_wrappers", ())] if not _not_a_play(it)]

    def unrecorded(it) -> bool:
        place = compiler.places.get(id(it))
        if place is not None and isinstance(place.parent, AnimationGroup):
            return False  # a member: its container's form holds it whole
        if not getattr(it, "mobjects", ()) and getattr(it, "group", None) is None:
            return False  # no subject
        return not _served_play(it)

    it = next((x for x in plays if _morphs(x)), None) or \
        (next((x for x in plays if unrecorded(x)), None) if whole else None)
    if it is not None:
        morphs = _morphs(it)
        who = _an_attached_updater(compiler, handles)
        name = _who_at(lambda: _updater_name(who[0]), who[1]) if who is not None else "an updater"
        # each code's fix (c3.toml) is the refusal's second sentence: no form builds yet in such a scene
        code, what = ("BAKE_UPDATER_BESIDE_MORPH", "which morphs an object") if morphs else \
            ("BAKE_UPDATER_BESIDE_UNRECORDED_PLAY", "in a form this build has not compared with Manim CE")
        raise _diagnostic(code, f"the scene attaches {name} and plays {_play(it)} at {_where(it.site)}, {what}.",
                          who[1] if who is not None else None)


_TOUCHED: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()  # compiler -> `_touching`'s


def _touching(compiler) -> dict:
    """`id(handle) -> (handle, item)`: each handle in the family of an object a play names
    (`_handles`: its subject, its target, the groups it makes; a wait, an updater item, a `Do`
    and an `Add`, which changes no object, name none), the first such play in the timeline's
    order kept: what the reads' checkpoint (`callform.Call.unanswered`) asks. Walked through
    `_submobjects`, which makes no view, so it can be asked inside a call."""
    got = _TOUCHED.get(compiler)
    if got is None:
        from palladion.animation.add import Add

        got = {}
        for item in [*compiler.items, *compiler.__dict__.get("_wrappers", ())]:
            if _not_a_play(item) or isinstance(item, Add):
                continue
            stack = [h for h in item._handles() if h is not None]
            while stack:
                h = stack.pop()
                if id(h) not in got:
                    got[id(h)] = (h, item)
                    stack.extend(h._submobjects)
        _TOUCHED[compiler] = got
    return got


def _an_attached_updater(compiler, handles):
    """`(fn, site)` of an updater the scene attaches: the first a handle's calls before the timeline
    leave attached (replayed as `_attached` does), else the first the timeline adds; None where
    neither is found."""
    from .updaters import _AddUpdater, _events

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
                    fns.append((e.fn, e.site))
                elif e.kind == "remove":
                    fns = [f for f in fns if not f[0] == e.fn]
                elif e.kind == "clear":
                    fns = []
            if fns:
                return fns[0]
    for it in compiler.items:
        if isinstance(it, _AddUpdater) and getattr(it, "site", None) is not None:
            return it.update_function, it.site
    return None


def _morphs(item) -> bool:
    from palladion.morph.fade import FadeTransform
    from palladion.morph.matching import TransformMatchingShapes
    from palladion.morph.morphing import Morphing

    return isinstance(item, (Morphing, TransformMatchingShapes, FadeTransform))


def _not_a_play(item) -> bool:
    """An item that plays nothing on what it names: a wait, a `Do`, an updater's attachment
    or removal, or the timeline's own grouping."""
    from palladion.animation.do import Do
    from palladion.timeline.animation import Hold, Wait, _Group

    from .updaters import _UpdaterItem

    return isinstance(item, (Wait, Hold, Do, _UpdaterItem, _Group))


class _Merged:
    """A presence write the compile merged at its instant with others (`write_presence`'s
    `presence_merged`), which the package holds as one write, the one kept: the clip, proxied,
    with each write there (`events`: `(origin, what it is)`, by origin in Manim's order
    (`_RANK`), then the timeline's; a write the bake cannot place has no origin). Whatever the
    values (an Add's on and a replacement's off at once may leave the property as it was), it is
    several writes at one instant."""

    def __init__(self, clip, events: list):
        self._clip, self.events = clip, events

    def __getattr__(self, name):
        return getattr(self._clip, name)


def _merged(compiler, c, node, frames):
    """Clip `c` as a `_Merged` where the compile merged other presence writes into it at its
    instant, else `c`."""
    held = compiler.__dict__.get("presence_merged", {}).get(id(c.interval))
    if held is None or held[0] is not c.interval or isinstance(frames, Exception) or frames[0] != frames[1]:
        return c
    text = _clip_text(c, node)
    events = []
    for ev in held[1]:
        site = getattr(ev.item, "site", None)
        label = ("on" if ev.value else "off") + (f" at {_where(site)}" if site else "")
        try:
            span = _frames(compiler, ev.interval, text)
        except UpdaterRefused:
            events.append((len(_RANK), ev.order, None, f"the presence write {label}, which this build cannot place"))
            continue
        start = ev.which == "start"
        at = span[0] if start else span[1]
        origin = _edge_origin(compiler, ev.interval, start, span, at, text) if at == frames[0] else BODY
        events.append((_RANK[origin], ev.order, origin, f"{_WHERE[origin]} {label}"))
    events.sort(key=lambda e: e[:2])
    return _Merged(c, [(origin, label) for _, _, origin, label in events])


def _root_span(compiler, iv, text):
    """The first and last frame of the root child that holds the item whose interval `iv` is
    (`Compiler.root_child`); None where none is found or placed."""
    item = _item_of(compiler, iv)
    if item is None:
        return None
    try:
        return _frames(compiler, compiler.root_child(item), text)
    except (ValueError, UpdaterRefused):
        return None


@dataclass(frozen=True)
class _Fact:
    """One property as a build depends on it (`_Compiled.fact`, else the live node's for a node
    the compile without the bakes does not emit): `clips`, `(frames, clip, origin)` of each clip
    that writes it, `frames` its first and last frame or the refusal of a clip the bake cannot
    place, `origin` where its change stands among its frame's calls (`CLEANUP`, `BODY`, `BEGIN`);
    `base`, its stored base; `reads`, `(node, prop)` of each node property the clips' and the
    base's expressions read; `blocker`, the first thing they read that is not a node property
    (a box, a world transform, a runtime input), or None; `timed`, whether they read the
    scene's time; `step`, a step clip among the clips, or None."""

    clips: tuple
    base: object
    reads: tuple
    blocker: str | None
    timed: bool
    step: object = None


def _fact_of(base, clips: tuple) -> _Fact:
    from palladion.expr import Expr, leaves
    from palladion.ir.schema_fb import ExprOp as Op

    values: list = []
    step = None
    for _, c, _ in clips:
        if c.kind == "step" and step is None:
            step = c
        values += [c.start, c.end, c.rate, *c.expr]
    values.append(base)
    exprs = []
    while values:
        v = values.pop()
        if isinstance(v, Expr):
            exprs.append(v)
        elif isinstance(v, (tuple, list)):
            values.extend(v)
    reads: list = []
    blocker, timed = None, False
    for e in exprs:
        for leaf in leaves(e):
            if leaf.op == Op.Time:
                timed = True
            elif leaf.op == Op.RuntimeInput:
                blocker = blocker or "a runtime input"
            elif leaf.op == Op.Read:
                t = leaf.owner
                if getattr(t, "channel", None) == "property" and t.node is not None:
                    reads.append((t.node, _prop_name(t.node, t.property)))
                elif blocker is None:
                    where = _node_text(t.node) if getattr(t, "node", None) is not None else "a node"
                    blocker = f"the {str(t.channel).replace('_', ' ')} of {where}"
    return _Fact(tuple(clips), base, tuple(reads), blocker, timed, step)


def _preorder(root) -> list:
    """The tree under `root` as the wire numbers it (`core.scene._Emitter._emit`)."""
    out, stack = [], [root]
    while stack:
        n = stack.pop()
        out.append(n)
        stack.extend(reversed(n.children))
    return out


@dataclass(frozen=True)
class Verification:
    """What the build of one compile's wire must check before it uses the package
    (`accept`): `samples`, the samples that compile played (`provide`'s), or None where it
    played none (`NOTHING`). Made by that compile (`compiled`), and travelling with its wire:
    never read from the scene, which a later compile, or a failed one, may have played
    other samples into."""

    samples: Samples | None


NOTHING = Verification(None)  # a compile that played no samples: its build checks nothing


@dataclass
class _Holder:
    scene: object
    samples: Samples | None = None


def compiled(scene, *, for_build: bool = False) -> tuple[bytes, Verification]:
    """`scene`'s wire (`scene.to_wire()`, `for_build` passed where set) and the verification
    its build owes (`Verification`): the samples this compile played, else `NOTHING`. A
    compile that raises leaves no record. Every path that builds a package from a compile
    compiles through this and accepts the package with its record (`accept`)."""
    holder = _Holder(scene)
    stack = _COMPILING.__dict__.setdefault("open", [])
    stack.append(holder)
    try:
        wire = scene.to_wire(for_build=True) if for_build else scene.to_wire()
    finally:
        stack.remove(holder)
    return wire, (NOTHING if holder.samples is None else Verification(holder.samples))


def _played(scene, samples: Samples) -> None:
    """Notes that the running compile of `scene` plays `samples`, in the record of the
    innermost `compiled` that runs it."""
    for holder in reversed(getattr(_COMPILING, "open", ())):
        if holder.scene is scene:
            holder.samples = samples
            return


def accept(verification: Verification, package) -> None:
    """The build's acceptance of `package`, built from the wire whose compile made
    `verification` (`compiled`): where that compile played a bake's samples, every value the
    bake served its steps is checked against the package (`verify`), and a value that differs
    refuses it (`BAKE_SERVED_READ_DIFFERS`); `NOTHING` needs nothing. Every path that builds a
    package from a compile calls it before it uses the package (the runner's build, the
    release grid's, the tests' `golden.Evaluated`): verifying is part of building from played
    samples, never a step a caller may leave out."""
    if not isinstance(verification, Verification):
        raise TypeError(f"accept() takes the Verification compiled() gives with the wire, not "
                        f"{type(verification).__name__}")
    if verification.samples is not None:
        verify(verification.samples, package)


def provide(scene, samples: Samples) -> None:
    """Hands `samples` (`record`'s) to the next compile of `scene`, which plays them back."""
    if not isinstance(samples, Samples):
        raise TypeError(f"provide() takes the Samples record() gives, not {type(samples).__name__}")
    _SAMPLES[scene] = samples


def _pld_ir(what: str) -> str:
    """The `pld-ir` the compile's solve runs (`timeline.solve.tool`), else the solve's own
    refusal of a missing tool: the environment's, not the scene's."""
    from palladion.timeline import solve

    exe = solve.tool()
    if exe is None:
        raise solve.SolverMissing(f"{what}, and no pld-ir is found: build the release preset, or set PALLADION_PLD_IR")
    return exe


class _OutOfRange(RuntimeError):
    """`pld-ir evaluate`'s refusal of a range of frames the package does not have (`frame`, the
    first end it checked that is out of range): a package shorter than the frames asked."""

    def __init__(self, message: str, frame: int):
        super().__init__(message)
        self.frame = frame


def _evaluated_lines(exe: str, package: str, frames=None):
    """`pld-ir evaluate`'s lines for `package` (over `frames`, `(a, b)`, else the scene's),
    streamed: `(frame, line)`, the line unparsed. Its process is ended when the stream is. A
    range the package does not have raises `_OutOfRange` (the tool checks both ends before it
    prints a frame); any other failure of the tool, a RuntimeError."""
    import re
    import subprocess
    import tempfile

    args = [exe, "evaluate", package] + ([] if frames is None else ["--frames", f"{frames[0]}:{frames[1]}"])
    with tempfile.TemporaryFile() as err:
        proc = subprocess.Popen(args, stdout=subprocess.PIPE, stderr=err)
        try:
            for line in proc.stdout:
                yield line
            if proc.wait() != 0:
                err.seek(0)
                text = err.read().decode(errors="replace").strip()
                out = re.fullmatch(r"pld-ir: frame (-?\d+) is out of range", text)
                if out is not None:
                    raise _OutOfRange(f"pld-ir evaluate {package}: {text}", int(out.group(1)))
                raise RuntimeError(f"pld-ir evaluate {package}: {text}")
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.wait()
            proc.stdout.close()


def _properties(line: bytes, wanted=None) -> list:
    """An evaluated line's nodes in the package's order, each its properties (`{name: hex
    components}`), or None for a node whose position is not in `wanted` (all where None)."""
    import json

    nodes = json.loads(line)["nodes"]
    return [rec["properties"] if wanted is None or i in wanted else None for i, rec in enumerate(nodes.values())]


class _Evaluation:
    """The scene built without its bakes (`_without_bakes`'s wire) and evaluated frame by frame
    with `pld-ir evaluate`, read ascending as the loop runs: built at the first value asked,
    and only frames k - 1 and k of the furthest asked kept, each only the nodes `wanted`
    names (the nodes with clips). A node is its position among the package's nodes (`order`,
    the nodes that compile emitted, which are the author's own node objects: the loop's
    compile finds the same ones)."""

    def __init__(self, wire: bytes, stem: str, nodes: list):
        self.wire, self.stem = wire, stem
        self.order = nodes  # the package's nodes, as the compile emitted them (`_without_bakes`)
        self.dir = None
        self.lines = None  # the stream, once opened
        self.frame = -1  # the last frame read off the stream
        self.raw: dict = {}  # frame -> its line, for frames k - 1 and k
        self.parsed: dict = {}  # frame -> `_properties`
        self.count = None  # the package's nodes
        self.wanted = None  # set by the loop: the node positions worth keeping
        self.ended = False

    def _open(self) -> None:
        import subprocess
        import tempfile

        exe = _pld_ir(f"this build reads the values other clips animate from the scene {self.stem} built without its "
                      "updaters, as that package evaluates them")
        self.dir = Path(tempfile.mkdtemp(prefix="palladion-bake-"))
        wire, package = self.dir / "plain.wire", self.dir / "plain.pldn"
        wire.write_bytes(self.wire)
        built = subprocess.run([exe, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
        if built.returncode != 0:
            raise RuntimeError(f"this build builds the scene {self.stem} without its updaters to read the values other "
                               f"clips animate, and that build failed: {built.stderr.strip()}")
        self.lines = _evaluated_lines(exe, str(package))

    def value(self, pos: int, prop: str, frame: int):
        """`prop` of the package's node at `pos` at the start of `frame`, as numbers; None
        where the scene has no such frame, or the evaluation no property of that name. Frames are
        asked ascending, none before the last asked less one."""
        if frame < 0:
            return None
        if self.lines is None:
            self._open()
        while self.frame < frame and not self.ended:
            line = next(self.lines, None)
            if line is None:
                self.ended = True
                break
            self.frame += 1
            self.raw[self.frame] = line
            for old in [f for f in self.raw if f < self.frame - 1]:
                del self.raw[old]
                self.parsed.pop(old, None)
        if frame not in self.raw:
            if frame < self.frame - 1:
                raise RuntimeError(f"internal: the bake asked frame {frame} of the evaluation after frame {self.frame}")
            return None
        got = self.parsed.get(frame)
        if got is None:
            got = self.parsed[frame] = _properties(self.raw[frame], self.wanted)
            self.count = len(got)
        if not 0 <= pos < len(got) or got[pos] is None:
            raise RuntimeError(f"internal: the bake asked node {pos} of the evaluation, which keeps "
                               f"{sorted(self.wanted or ())} of {len(got)}")
        comps = got[pos].get(prop)  # a property the evaluation names otherwise (a camera's, a light's): None
        return None if comps is None else tuple(float.fromhex(v) for v in comps)

    def nodes(self) -> int:
        """How many nodes the package has, read from its first frame."""
        if self.count is None:
            if self.lines is None:
                self._open()
            if self.frame < 0:
                line = next(self.lines, None)
                if line is None:
                    self.ended = True
                    return 0
                self.frame = 0
                self.raw[0] = line
            self.count = len(_properties(self.raw[min(self.raw)], ()))
        return self.count

    def close(self) -> None:
        if self.lines is not None:
            self.lines.close()
            self.lines = None
        if self.dir is not None:
            import shutil

            shutil.rmtree(self.dir, ignore_errors=True)
            self.dir = None


def verify(samples: Samples, package) -> None:
    """Checks every value the loop served a step (`Samples.served`) against the finished
    package (built from the compile that played `samples`), bit for bit, evaluated with
    `pld-ir evaluate`: the first that differs is refused by name (`BAKE_SERVED_READ_DIFFERS`).
    The root `I1` exception's "verified at build"."""
    served = sorted(samples.served, key=lambda v: (v.at, v.node, v.prop))
    if not served:
        return
    exe = _pld_ir("this build checks the values its updater calls read against the package it built")
    last = _last_frame(exe, package)
    past = next((v for v in served if v.at > last), None)
    if past is not None:  # `pld-ir evaluate` gives a frame past the scene's end as its held values: refused first
        raise _missing_frame(past)
    wanted = {v.node for v in served}
    j = 0
    for a, b in _runs([v.at for v in served]):
        j = _verify_run(exe, package, served, j, a, b, wanted)
    if j < len(served):
        raise _missing_frame(served[j])


# A gap of at most this many frames between two frames that hold checks is evaluated rather than
# split into a second `pld-ir evaluate` process, whose start (reading and checking the package,
# making its evaluator) costs about as much as evaluating that many frames. Measured on S02 (a
# 4 MB package, 1521 frames; eng2): a process start 0.19 s, a frame evaluated and passed over
# 0.007 s, so 0.19 / 0.007 = 27. A frame list evaluated in one process would remove the start's
# cost altogether (a change to `pld-ir evaluate`).
_GAP_FRAMES = 27


def _runs(frames) -> list:
    """The ranges `(a, b)` (b exclusive) `verify` evaluates for the frames that hold checks,
    `frames` ascending: each a run of them, cut where the frames between two of them are more than
    `_GAP_FRAMES` (each frame is a pure function of the package and its time, so a range starts
    anywhere)."""
    out: list = []
    for f in frames:
        if out and f - out[-1][1] <= _GAP_FRAMES:
            out[-1][1] = f + 1
        else:
            out.append([f, f + 1])
    return [tuple(r) for r in out]


def _verify_run(exe, package, served, j: int, a: int, b: int, wanted) -> int:
    """Checks the served values at frames a..b-1 (from `served[j]` on, sorted by frame) against
    the package's evaluation of that range; returns the index of the first value after it."""
    count = 0
    lines = _evaluated_lines(exe, str(package), (a, b))
    try:
        for frame, line in enumerate(lines, a):  # to the stream's end, where the tool's exit is checked
            count += 1
            if frame >= b:
                raise RuntimeError(f"internal: pld-ir evaluate gave more than the {b - a} frames {a}:{b} asked")
            if j < len(served) and served[j].at != frame:
                continue
            _verify_frame(served, j, frame, _properties(line, wanted))
            while j < len(served) and served[j].at == frame:
                j += 1
    except _OutOfRange as e:  # the package is shorter than the frames the bake served
        v = next((v for v in served if v.at == e.frame), served[-1])
        raise _missing_frame(v) from e
    finally:
        lines.close()  # early only where a value differs: the process is ended
    if count != b - a:
        raise _missing_frame(served[j] if j < len(served) else served[-1])
    return j


def _last_frame(exe: str, package) -> int:
    """The last frame of the built package: its root interval's solved end (the frame at the
    scene's end, which `pld-ir evaluate` gives with the others)."""
    import json
    import subprocess

    done = subprocess.run([exe, "dump", str(package)], capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError(f"pld-ir dump {package}: {done.stderr.strip()}")
    dump = json.loads(done.stdout)
    root = dump["composition"]["timing"].get("root", 0)
    return int(dump["baked"]["solved"][root]["end"])


def _missing_frame(v: Served):
    return _diagnostic("BAKE_SERVED_READ_DIFFERS",
                       f"this build gave an updater call {v.prop} of {v.key} at frame {v.frame}, and the package "
                       f"built has no "
                       f"frame {v.at}.")


def _verify_frame(served, j: int, frame: int, nodes: list) -> None:
    import struct

    while j < len(served) and served[j].at == frame:
        v = served[j]
        j += 1
        got = tuple(float.fromhex(x) for x in nodes[v.node][v.prop]) if v.node < len(nodes) else None
        if got is not None and len(got) == len(v.value) and all(
                struct.pack("<d", x) == struct.pack("<d", y) for x, y in zip(got, v.value, strict=True)):
            continue
        raise _diagnostic("BAKE_SERVED_READ_DIFFERS",
                          f"this build gave an updater call {v.prop} of {v.key} at frame {v.frame} as "
                          f"{_shown(v.value)} "
                          f"(the value {'at the start of' if v.side == 'right' else 'just before'} that frame), "
                          f"and the package built evaluates it as "
                          f"{_shown(got) if got is not None else 'nothing (no such node)'} at frame {v.at}.")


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

# what marks a checkout's root: a repository's `.git` (a directory, or a worktree's file), or
# `.pld-sync-commit`, since the gate hosts' synced checkouts have no `.git` (if `tools/on` ever
# writes another marker, this line moves with it)
_ROOT_MARKS = (".git", ".pld-sync-commit")


def scene_seed(scene) -> str:
    """The scene's part of the entropy stream's key (`entropy`), and the key a builder run
    hands `seed_generators`: `"scene:"` and the scene's lock directory (`Scene.lock_dir`: beside
    the scene script, else beside the file that made the scene; a relative one under the
    working directory, as the scene's lock reader takes it), as a POSIX path relative to the
    checkout that holds it (the nearest directory above it with a `.git` or a host sync's
    `.pld-sync-commit`), else as its own directory's name and its name. Never absolute, so a
    scene draws the same in every checkout and on every host. Scenes that share a lock
    directory share the key; outside a checkout, so do two scripts of one directory name and
    file name in different places. A gap: a set `lock_dir` written with `..` through a
    symbolic link is collapsed as written here, while the lock reader follows the link, so it
    can share a key with another lock directory's scene."""
    lock = getattr(scene, "lock_dir", None) or "scene.lock"
    # as the scene's lock reader anchors it (`Scene._lock_sources`, which also opens the blob
    # store): read already, as it was fixed; else against the working directory, now
    if not getattr(scene, "_lock_read", False):
        lock = Path(lock).absolute()
    lock = Path(os.path.normpath(lock))  # one directory written two ways (`a/../b`) is one key
    for up in lock.parents:
        if any((up / mark).exists() for mark in _ROOT_MARKS):
            return f"scene:{lock.relative_to(up).as_posix()}"
    return f"scene:{lock.parent.name}/{lock.name}"


def seed_generators(key: str) -> None:
    """Seeds the global generators (`random`, `numpy.random`) from a scene's key, as a builder
    run does before the script's first line: an author's own seeding then stands, and an
    unseeded script draws the same in every run. `key` is the scene's `scene_seed`, the
    string the bake's entropy stream is keyed by."""
    seed = int.from_bytes(hashlib.sha256(key.encode("utf-8")).digest()[:4], "little")
    random.seed(seed)
    np.random.seed(seed)


@contextlib.contextmanager
def _latching(who):
    """The latch (M1's section 4.1): a refusal, by any guard or primitive, handled in any code
    but the SDK's audited catches that keep the value symbolic (`_symbolic_catches`, by code
    identity) fails the call, the author's own catch included; a primitive's refusal latches as
    it is raised (`Call.refuse`). Watched through `sys.monitoring`'s EXCEPTION_HANDLED event,
    on a tool id of the call's own."""
    mon = sys.monitoring
    tool = next((i for i in (5, 4, 3, 2, 1, 0) if mon.get_tool(i) is None), None)
    if tool is None:
        held = ", ".join(sorted({str(mon.get_tool(i)) for i in range(6)}))
        raise RuntimeError(f"the bake watches a step's caught refusals through sys.monitoring, and all six of its "
                           f"tool ids are held by other tools ({held}). Run the build without them.")
    thread = threading.get_ident()

    from palladion.ir.diagnostics import DiagnosticError
    from palladion.mobject.stepping import CALL

    symbolic = _symbolic_catches()

    def on_handled(code, offset, exc):
        if threading.get_ident() == thread and isinstance(exc, (DiagnosticError, UpdaterRefused)) \
                and code not in symbolic:
            call = CALL.get()
            if call is not None and call.latched is None:
                call.latched = exc

    handled = mon.events.EXCEPTION_HANDLED
    mon.use_tool_id(tool, "palladion: refusals caught in a baked step")
    try:
        mon.register_callback(tool, handled, on_handled)
        mon.set_events(tool, handled)
        yield
    finally:
        mon.set_events(tool, 0)
        mon.register_callback(tool, handled, None)
        mon.free_tool_id(tool)


_SYMBOLIC: frozenset | None = None


def _symbolic_catches() -> frozenset:
    """The code objects (nested ones included) of the SDK's catches of root I1's refusal that a
    step can reach and that keep the value symbolic or refuse it later by name (M1's section
    4.1 audit): `plot._values.constant` (None: not a constant, kept an expression),
    `GraphMethods._probe` (None, refused at the drawn map), `membership._frames` and
    `add_as_drawn` (the refusal kept, raised where the owner is needed), and the bake's own
    (`_context`, `_animated_reads`, `_signatures`). Every other handler of a refusal in a call
    latches it, an SDK catch that falls back to a concrete value (`Arc.get_arc_center`'s
    ORIGIN) included."""
    global _SYMBOLIC
    if _SYMBOLIC is None:
        from palladion.mobject import membership
        from palladion.plot import _values
        from palladion.plot.graphing import GraphMethods

        out, stack = set(), [f.__code__ for f in (_values.constant, GraphMethods._probe, membership._frames,
                                                  membership.add_as_drawn, _context.__wrapped__,
                                                  _animated_reads.__wrapped__, _signatures)]
        while stack:
            c = stack.pop()
            if c not in out:
                out.add(c)
                stack.extend(k for k in c.co_consts if isinstance(k, type(c)))
        _SYMBOLIC = frozenset(out)
    return _SYMBOLIC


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
    plain: bool = False  # the compile without the bakes' clips (`_without_bakes`): it emits nothing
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

    s = compiler.s  # a compile that steps the bake (`record`'s, its plain one's, or one given samples), whose
    # package is built: a compile given none refuses below as it did, needing the runner's two (BAKE_NEEDS_RUNNER)
    _refuse_beside_animation(compiler, handles, whole=getattr(_PLAIN, "scene", None) is s or
                             getattr(_RECORDING, "scene", None) is s or s in _SAMPLES, dos=dos, cause=cause)
    manim = compiler.frame_clock == "manim"
    if manim and dos:  # its place among the frame's calls is not read under that clock yet
        d = dos[0]
        from palladion.timeline.clock_fallback import clock_only

        raise clock_only(UpdaterRefused(f"{d._text()} at {_where(d.site)} runs in a scene on Manim's frame clock "
                                        "(Scene(frame_clock=\"manim\")), where this build does not yet place a Do "
                                        "among a frame's updater calls. Build the scene on the default clock."))
    sched = Schedule(compiler, items, handles)
    for d in dos:
        _placed(sched.clock, d)
    runs = list(sched.produce(handles))
    _refuse_blocked(compiler, sched, runs, handles, items)
    cuts = None if manim else _cuts(sched, runs)
    if manim:
        _refuse_unkeyed(sched, items)
    scene = compiler.s
    plain = getattr(_PLAIN, "scene", None) is scene
    recording = not plain and getattr(_RECORDING, "scene", None) is scene
    samples = None if recording or plain else _SAMPLES.pop(scene, None)
    if samples is not None:
        _played(scene, samples)
    if not recording and not plain and samples is None:
        raise _diagnostic("BAKE_NEEDS_RUNNER", f"the scene {_stem(scene)} has a Python stepped bake ({_why(cause, dos)}), "
                          "which needs two builder runs, and this compile was given no samples.") from cause
    if not manim:  # the solver's frames, whatever the order route; never a windows answer (none is read
        compiler.require_solve()  # under Manim's clock, whose frames are its arithmetic: `_frames`)
    p = _Plan(sched, runs, dos, list(handles), samples, recording, cause, plain=plain, cuts=cuts)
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
    if p.plain:  # no step runs and no clip is written: the bakes' properties keep what the timeline writes
        _PLAIN.compiler = compiler  # for the completed compile's facts (`_Compiled`)
        return True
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

_CALL = threading.local()  # .family: the call context running (`callform.Call`); .base: the frame of its step


_MISSING = object()


def _authors_class(k) -> bool:
    """Whether class `k` is the author's (defined outside palladion, Python and the
    libraries it uses)."""
    from .updaters import _author_file

    mod = sys.modules.get(k.__module__)
    f = getattr(mod, "__file__", None)
    return f is not None and _author_file(f)


_SDK_NAMES: dict = {}  # a class -> the instance attributes the SDK keeps on its objects


def sdk_names(cls) -> frozenset:
    """The instance attributes the SDK's own code keeps on an object of `cls`, decided from the
    class: the views' bookkeeping (`VIEW_BOOKKEEPING`), and each name an SDK class of its MRO
    assigns on its own instance in its methods (`self.name = ...`, `self.name += ...`,
    `self.__dict__["name"] = ...`, `setattr(self, "name", ...)`). The author's own state on a
    handle is every other name, an author's class's own assignments included."""
    got = _SDK_NAMES.get(cls)
    if got is not None:
        return got
    import ast
    import inspect

    from palladion.mobject.animate import VIEW_BOOKKEEPING

    names = set(VIEW_BOOKKEEPING)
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
            names.update(_assigned_on(fn, me))
    got = _SDK_NAMES[cls] = frozenset(names)
    return got


def _assigned_on(fn, me: str) -> set:
    """The attribute names function `fn` assigns on its parameter `me`."""
    import ast

    def is_me(x) -> bool:
        return isinstance(x, ast.Name) and x.id == me

    out = set()
    for node in ast.walk(fn):
        targets = node.targets if isinstance(node, ast.Assign) else \
            [node.target] if isinstance(node, (ast.AugAssign, ast.AnnAssign)) else []
        for t in targets:
            for x in ast.walk(t):
                if isinstance(x, ast.Attribute) and is_me(x.value):
                    out.add(x.attr)
                elif isinstance(x, ast.Subscript) and isinstance(x.value, ast.Attribute) \
                        and x.value.attr == "__dict__" and is_me(x.value.value) \
                        and isinstance(x.slice, ast.Constant) and isinstance(x.slice.value, str):
                    out.add(x.slice.value)
        if isinstance(node, ast.Call) and len(node.args) >= 2 and is_me(node.args[0]) \
                and isinstance(node.args[1], ast.Constant) and isinstance(node.args[1].value, str) \
                and (isinstance(node.func, ast.Name) and node.func.id == "setattr"
                     or isinstance(node.func, ast.Attribute) and node.func.attr == "__setattr__"):
            out.add(node.args[1].value)
    return out


def textwrap_dedent(src: str) -> str:
    import textwrap

    return textwrap.dedent(src)


class Builder:
    """The bake's callout core (the amendment's section (e): one call per order group and frame,
    given the due steps and their dt, returning the writes): `call` runs one handle's updaters
    once on running views whose reads come from `source`, and gives what they wrote. The caller
    keeps the working values (the loop, `_Loop`; under Y the stage's builder session)."""

    def __init__(self, source: running.Source, targets=None, handles=None, seed=None):
        self.source = source
        # the scene's part of the entropy stream's key (`entropy`): the scene `record` compiles
        # (`scene_seed`); empty outside a record (a test driving the builder)
        if seed is None:
            scene = getattr(_RECORDING, "scene", None)
            seed = scene_seed(scene) if scene is not None else ""
        self.seed = seed
        # the frame of the last call and how many calls each place has had in it: the key's
        # occurrence, so two calls at one place in a frame draw apart
        self._frame, self._occurred = None, {}
        # the scene's handles' families, whose SDK state each call keeps as it was (`_Watch`); None:
        # the called handle's family alone, and none for a `Do`
        self.watch = None if handles is None else _Watch(_family(handles))
        # the loop's builder reads the handles a call did not reach once a frame (`settle`)
        self.per_frame = False
        self.frame_calls: list = []  # the updaters called since the last `settle`
        # called with `(id(node), prop) -> node` for what a call wrote and the updater that made
        # each (`origin`), before its values are taken (the loop's refusals that hold whatever
        # the values are)
        self.targets = targets
        self.origin = lambda key: None  # the last call's: `(id(node), prop)` -> the updater that made it
        # id(handle) -> (handle, {name: value}): the undrawn SDK state calls left (`_UNDRAWN`),
        # a working value each later call starts from, as Manim's next call does
        self.carried: dict = {}

    def call(self, handle, steps, frame: int, place=None, at=None) -> dict:
        """Runs `steps`, each `(fn, dt)` (`dt` None for an updater that takes none), in order on
        `handle` itself (M1's section 4.1: its own class, members and Python state), with the
        SDK's primitives journalling into one call context (`callform.Call`), and returns
        `(id(node), prop) -> (node, components)` for each property they wrote; `origin` then
        names the updater whose step made each value. `place` names the call among its frame's
        (the loop's: the run, its calls' keys and their side), for the entropy stream's key;
        by default the updaters' names. `at` is the key's frame part (the loop's: the frame less
        the run's first frame), by default `frame`."""
        who = [None]
        if place is None:
            place = ("call", tuple(_updater_name(fn) for fn, _ in steps))
        made: dict = {}  # (id(node), prop) -> the updater whose step last changed its value
        seen: dict = {}
        watch = self.watch if self.watch is not None else _Watch(_family([handle]))
        whole = self.watch is None or not self.per_frame
        if not whole:
            self.frame_calls.extend(fn for fn, _ in steps)
        key = self._key(frame, place, frame if at is None else at)
        self._reasons()
        with _context(self.source, lambda: _updater_name(who[0]), handle, watch, self.carried, whole, key) as call:
            for fn, dt in steps:
                who[0] = fn
                _STEP.fn = fn
                _CALL.base = sys._getframe()
                try:
                    if dt is None:
                        fn(handle)
                    else:
                        fn(handle, dt)
                finally:
                    _CALL.base = None
                if len(steps) > 1:  # which step made each value, for the refusals that name it
                    now = _signatures(call)
                    for key, sig in now.items():
                        was = seen.get(key)
                        for k, x in enumerate(sig):
                            if was is None or len(was) != len(sig) or was[k] != x:
                                made[(key, k)] = made[key] = fn
                    seen = now
            changes = _lowered(call)  # within the source's lifetime: an owner's frame is read as it serves it
        last = who[0]
        # the updater whose step last changed the value's component `k`, or any of them
        self.origin = lambda key, k=None: made.get(key if k is None else (key, k), last)
        if self.targets is not None:  # the loop's refusals that hold whatever the values are: first
            self.targets({(id(c.node), c.prop): c.node for _, cs in changes for c in cs}, self.origin)
        written = _written(call, changes, self.origin, frame)
        call.check_unserved()
        _merge(self.carried, call.carry)  # once nothing more refuses the call
        return written

    def _reasons(self) -> None:
        """A call's refusals name why its source served it nothing (`_Working.why`), fresh per call."""
        why = getattr(self.source, "why", None)
        if isinstance(why, dict):
            why.clear()
        _WHY.why = why

    def _key(self, frame: int, place, at) -> tuple:
        """The entropy stream's key of a call at `place` in `frame` (`entropy.stream`): the
        scene, `at` (the loop's: a run's call, its frame less the run's first frame; a Do's,
        "", its place naming it), the place, its occurrence among the frame's calls at that
        place (a non-static wait's first frame calls a handle twice on one side), and the
        callout (0 until a frame makes more than one)."""
        if frame != self._frame:
            self._frame, self._occurred = frame, {}
        place = repr(place)
        n = self._occurred.get(place, 0)
        self._occurred[place] = n + 1
        return (self.seed, at, place, n, 0)

    def settle(self, frame: int) -> None:
        """After a frame's calls (the loop's builder, `per_frame`): the SDK state of the handles no
        call of it reached, read once (`_Watch.settle`), a change put back and refused, naming the
        frame's updaters; their undrawn state carried."""
        if self.watch is None or not self.per_frame:
            return
        calls, self.frame_calls = self.frame_calls, []
        written = self.watch.settle(self.carried)
        if written:
            names = ", ".join(dict.fromkeys(_updater_name(fn) for fn in calls)) or "a call"
            _refuse_sdk_writes(written, lambda: f"a call of frame {frame} ({names})")

    def run_do(self, item, frame: int = 0, place=None, at=None) -> None:
        """Runs `item`'s callable (a `Do`) in a call context of its own, its reads served as a
        step's; it may change Python state only (a handle's base is refused, as after the
        timeline). `place` (the loop's: its callable's name and its place among the Dos with
        that name) and `at` (the loop's: "", the place naming the Do; by default `frame`) key
        its entropy stream, as a step's."""
        key = self._key(frame, place if place is not None else ("do", _callable_name(item.fn)), frame if at is None else at)
        self._reasons()
        with _context(self.source, item._text, None, self.watch or _Watch(()), self.carried, key=key) as call:
            _CALL.base = sys._getframe()
            try:
                item.fn(*item.args, **item.kwargs)
            finally:
                _CALL.base = None
            changes = _lowered(call)
        for h, changes in changes:
            c = changes[0]
            raise _diagnostic("BASE_EDIT_AFTER_TIMELINE",
                              f"{item._text()} at {_where(item.site)} changes the {c.prop} of {h!r}, the base of "
                              "a handle the timeline took; a Do changes only the Python state a bake reads.",
                              item.site)
        call.check_unserved()
        _merge(self.carried, call.carry)


@contextlib.contextmanager
def _context(source, who, handle, watch, carried=None, whole: bool = True, key=("", 0, "", 0, 0)):
    """One call context (`callform.Call`, set on `mobject.stepping.CALL`) around a baked call
    or a `Do`, from entry to return, refusal or exception: the source's reads, the guards, the
    concrete-use guard and the latch (`Call.check`: the first forbidden operation the call met,
    raised whether or not the author's code caught it). The SDK's own state of the handles
    `watch` holds (`_Watch`: the scene's handles' families) is as it was before the call, on an
    exception too, and a change of it is refused; the points of `handle`'s family take no item
    writes while it runs (`_freeze_points`); its undrawn state
    (`_UNDRAWN`) is `carried` from call to call, a working value, and on the handles only
    while a call runs: what the call left is staged on it (`Call.carry`), and the builder
    merges it once nothing more refuses the call (`_merge`). The operating system's entropy
    the call draws is served from `key`'s stream (`entropy.serving`)."""
    from palladion.core.nodes import _STEPPING as STEPPING
    from palladion.mobject.stepping import CALL

    from .callform import Call
    from .updaters import _Chain

    _refuse_nested()
    call = Call(_BakesOwn(source), who, _Chain())
    carried = {} if carried is None else carried
    applied = _carry_in(carried)
    watch.begin(applied)
    own = _family([handle]) if handle is not None else []
    frozen = _freeze_points(own)
    _active(1)  # before the context is set: a node access never meets a call the count misses
    token, node_token = CALL.set(call), STEPPING.set(call)
    _CALL.family = call
    try:
        try:
            with running.concrete(call.reads), _guards(who), _animated_reads(who), entropy.serving(key):
                yield call
                _check(call, who)
        except BaseException as e:
            if call.latched is not None and e is not call.latched and e.__cause__ is not call.latched:
                _check(call, who, e)  # a refusal the author's code caught, before what it raised after
            if isinstance(e, ValueError) and str(e) == "assignment destination is read-only":
                from palladion.compat import idioms

                try:  # an item write into a path's points (its own, or an array a read handed out)
                    idioms.idiom("Mobject", "points")
                except Exception as idiom:  # the points row's refusal, at the author's line of the write
                    raise _diagnostic("MANIM_IDIOM", _facts(idiom), _traceback_author_site(e)) from e
            raise
    finally:
        for a in frozen:
            a.setflags(write=True)
        STEPPING.reset(node_token)
        CALL.reset(token)
        _active(-1)  # after the reset
        _CALL.family = None
        _STEP.fn = None
        try:
            written = watch.end(call, own + [r._real for r in call.views.values()], whole)  # on an exception too
            _carry_records(call)
        finally:
            _carry_back(applied)
            watch.carried(applied)  # what the carry took back is the handles' own again
    _refuse_sdk_writes(written, who)


def _check(call, who, cause=None) -> None:
    """The call's latched refusal, if it met one: root I1's refusal of a value that varies,
    as the bake's `BAKE_ANIMATED_READ` (`_escaped`)."""
    e = call.latched
    if e is None:
        return
    if cause is not None:
        e.__cause__ = cause  # what escaped after it
    if getattr(e, "code", None) == "TIME_VARYING_READ":
        raise _escaped(e, who) from e
    raise e


# The SDK's undrawn state its own verbs change as Manim's do (a turn turns the sheen's direction):
# no frame draws it, since a sheen with a non-zero factor is refused as not in the package yet
# (`StyleMixin.set_sheen`, style.py), but the author reads it (`get_sheen_direction`), so it is
# carried from call to call as a working value (`Builder.carried`) and undone after each, not
# refused
_UNDRAWN = frozenset({"sheen_direction"})


def _active(by: int) -> None:
    """Counts the stepped bake calls active in any thread (`core.nodes._ANY`, the node guard's
    hint, and `mobject.stepping.ANY`, whose crossing of 0 sets the SDK hook modules' own hints,
    `stepping.count`), under one lock: `+=` on a module attribute is a read and a write that two
    threads can interleave even under the GIL, and a free-threaded build has none."""
    from palladion.core import nodes
    from palladion.mobject import stepping

    with stepping.LOCK:
        nodes._ANY += by
        stepping.count(by)


def _who_at(who, site) -> str:
    """The updater (or `Do`) and the author's line: a name that already carries its line (a
    lambda's) is not given it twice."""
    w = who()
    if " at " in w:
        return w
    return f"{w} at {_where(site) if site else 'an unknown line'}"


def _traceback_author_site(e):
    """The innermost frame of `e`'s traceback in an author's file, or None."""
    from .updaters import _author_file

    best, tb = None, e.__traceback__
    while tb is not None:
        if _author_file(tb.tb_frame.f_code.co_filename):
            best = (tb.tb_frame.f_code.co_filename, tb.tb_lineno)
        tb = tb.tb_next
    return best


def _freeze_points(family) -> list:
    """Makes the call's family's own point arrays (`_pts`) take no item writes while it runs,
    as every array a read hands out in a call takes none: the ones it froze, to thaw."""
    out = []
    for h in family:
        a = h.__dict__.get("_pts")
        if isinstance(a, np.ndarray) and a.flags.writeable:
            a.setflags(write=False)
            out.append(a)
    return out


def _carry_in(carried) -> list:
    """Puts the undrawn state earlier calls left on its handles for this call: `(handle,
    {name: value as it was})` to put back (`_carry_back`)."""
    applied = []
    for h, values in carried.values():
        d = h.__dict__
        applied.append((h, {n: d.get(n, _MISSING) for n in values}))
        d.update(values)  # a record is the carry's own object: the call edits a copy (`Call.style_of`)
    return applied


def _carry_records(call) -> None:
    """Stages on the call (`Call.carry`) the own style and background stroke records of each
    handle it edited (`Call.style_of`, `Call.background_of`), for the calls after it; its
    `_UNDRAWN` attributes are staged by the watch (`_Watch.end`)."""
    for r in call.views.values():
        d = r._real.__dict__
        for n, record in (("_style", r.style), ("_background", r.background)):
            if record is not None and _edited(record, d.get(n)):
                call.carry.setdefault(id(r._real), (r._real, {}))[1][n] = dict(record)


def _edited(record: dict, base) -> bool:
    """Whether the call's copy of a record (`Call.style_of`) holds a value its base does not, by
    identity: a value may be an expression, whose `==` builds a condition rather than answering."""
    return not isinstance(base, dict) or record.keys() != base.keys() \
        or any(v is not base[k] for k, v in record.items())


def _merge(carried, staged) -> None:
    """The undrawn state a call left (`Call.carry`), into the builder's (`Builder.carried`)."""
    for key, (h, values) in staged.items():
        carried.setdefault(key, (h, {}))[1].update(values)


def _carry_back(applied) -> None:
    for h, values in applied:
        d = h.__dict__
        for n, v in values.items():
            if v is _MISSING:
                d.pop(n, None)
            else:
                d[n] = v


def _family(handles) -> list:
    """Each handle of the families of `handles`, once."""
    out, seen = [], set()
    for top in handles:
        for h in top.get_family():
            if id(h) not in seen:
                seen.add(id(h))
                out.append(h)
    return out


_RECORDS = frozenset(("_style", "_background"))  # a handle's own style records: the carry's, the call edits copies


class _Watch:
    """The SDK's own state of each handle of `family` (`_family`: a scene's handles' families),
    kept as it was across a call and its changes found (`end`). A change is a name of the
    object's class (`sdk_names`) set, added or removed, or a list, dict or set it holds changed
    in place (shallow); the author's own names change freely.

    The handles' attribute values are read as one flat list and compared with the call's start
    by identity, in C; a position that differs is then looked up by name. Made once for a scene's
    builder, the previous call's end is the next call's start: between two calls nothing but the
    carry (`_carry_in`, `_carry_back`) changes a handle's attributes, so `begin` reads again only
    the handles the carry put state on, and the whole family where a handle's names changed."""

    def __init__(self, family):
        self.family = list(family)
        self.dicts = [h.__dict__ for h in self.family]
        self.at = {id(h): i for i, h in enumerate(self.family)}
        self.values = None  # the flat values as the previous call ended (`begin` then `end`)

    def _full(self) -> None:
        """The flat names and values, each handle's place in them, and the containers of each
        handle's own state with a copy of each."""
        self.lens = list(map(len, self.dicts))
        self.starts = [0, *_accumulate(self.lens)][:-1]
        self.names = list(_chain(map(dict.keys, self.dicts)))
        self.values = list(_chain(map(dict.values, self.dicts)))
        self.index = [i for i, k in enumerate(self.lens) for _ in range(k)]
        conts, where = ([], [], []), ([], [], [])
        for h, d in zip(self.family, self.dicts, strict=True):
            owned = sdk_names(type(h))
            for n, v in d.items():
                k = _CONTAINER.get(type(v))
                if k is not None and n in owned and n not in _RECORDS:
                    conts[k].append(v)
                    where[k].append((h, n))
        self.conts, self.where = conts, where
        self.copies = tuple(list(map(m, c)) for m, c in zip(_COPY, conts, strict=True))

    def begin(self, carried) -> None:
        """At a call's start, after the carry put its state (`carried`: `(handle, values)` each)."""
        if self.values is None:
            return self._full()
        self.carried(carried)

    def carried(self, carried) -> None:
        """The names the carry put on or took back from the handles (`_carry_in`, `_carry_back`),
        read again: only those, so a change elsewhere stays one. The carry's names are undrawn
        state and the style records (`_UNDRAWN`, `_RECORDS`), neither a container the watch
        compares in place, so a swapped record is one more value read."""
        if self.values is None:
            return
        for h, put in carried:
            i = self.at.get(id(h))
            if i is None:
                continue
            d = self.dicts[i]
            if len(d) != self.lens[i]:  # the carry put a name the handle had not, or took it back
                self._reslot(i, put)
                continue
            for p in range(self.starts[i], self.starts[i] + len(d)):
                if self.names[p] in put:
                    self.values[p] = d[self.names[p]]

    def _reslot(self, i: int, put) -> None:
        """Handle `i`'s names and values in the flat lists after the carry changed which names it
        has: its other names keep the values as they were, so a change of them stays one (a name
        gained elsewhere as absent before; one lost elsewhere kept, so the slot no longer matches
        the handle and `end` or `settle` reads it by name)."""
        a, k, d = self.starts[i], self.lens[i], self.dicts[i]
        before = dict(zip(self.names[a:a + k], self.values[a:a + k], strict=True))
        names = list(d.keys()) + [n for n in before if n not in d and n not in put]
        values = [d[n] if n in put else before.get(n, _MISSING) for n in names]
        self.names[a:a + k], self.values[a:a + k] = names, values
        self.index[a:a + k] = [i] * len(names)
        shift, self.lens[i] = len(names) - k, len(names)
        for j in range(i + 1, len(self.starts)):
            self.starts[j] += shift

    def end(self, call, near=(), whole: bool = True) -> list:
        """Puts back each change the call made (on an exception too), stages its undrawn state
        (`_UNDRAWN`) on the call (`Call.carry`), and gives `(handle, names, in_place)` for each
        handle whose own state it changed otherwise. `near`: the handles the call reached (its
        own family, the handles it journalled), looked at first; the containers are compared
        whole at every call; the other handles' names too unless `whole` is False, when the
        builder's `settle` reads them after the frame's calls."""
        found: dict = {}  # handle index -> {name: the value before, _MISSING where it was absent}
        reshaped = list(map(len, self.dicts)) != self.lens
        if reshaped:
            found = self._by_name()
        else:
            values, was = list(_chain(map(dict.values, self.dicts))) if whole else None, self.values
            for h in near:
                i = self.at.get(id(h))
                if i is None:
                    continue
                d = self.dicts[i]
                now = values[self.starts[i]:self.starts[i] + self.lens[i]] if whole else list(d.values())
                for p, v in enumerate(now, self.starts[i]):
                    if v is not was[p]:
                        found.setdefault(i, {})[self.names[p]] = was[p]
                        was[p] = v  # its value before is kept in `found`
            if whole:
                for p in _differing(values, was, 0, len(values)):
                    found.setdefault(self.index[p], {})[self.names[p]] = was[p]
        in_place = []
        for conts, copies, where in zip(self.conts, self.copies, self.where, strict=True):
            if not _same(conts, copies):
                in_place += [(w, c, k) for c, k, w in zip(conts, copies, where, strict=True) if not _same(c, k)]
        if not found and not in_place:
            return []
        return self._put_back(found, in_place, reshaped, call.carry)

    def settle(self, carried) -> list:
        """`end`'s reading of every handle's names, after a frame's calls read only what each
        reached: what they changed elsewhere put back, its undrawn state merged into `carried`
        (the calls succeeded), and `(handle, names, in_place)` for the rest."""
        if self.values is None:  # no call yet
            return []
        if list(map(len, self.dicts)) != self.lens:
            return self._put_back(self._by_name(), [], True, carried)
        values, found = list(_chain(map(dict.values, self.dicts))), {}
        for p in _differing(values, self.values, 0, len(values)):
            found.setdefault(self.index[p], {})[self.names[p]] = self.values[p]
        return self._put_back(found, [], False, carried) if found else []

    def _put_back(self, found, in_place, reshaped, carry) -> list:
        written: dict = {}
        for i, changes in found.items():
            h = self.family[i]
            d, owned = self.dicts[i], sdk_names(type(h))
            for n, was in changes.items():
                if n not in owned:
                    continue  # the author's own: it stands
                if n in _UNDRAWN and n in d:
                    carry.setdefault(id(h), (h, {}))[1][n] = d[n]
                else:
                    written.setdefault(id(h), (h, [], []))[1].append(n)
                if was is _MISSING:
                    d.pop(n, None)
                else:
                    d[n] = was
        for (h, n), c, k in in_place:
            _put_back(c, k)
            entry = written.setdefault(id(h), (h, [], []))
            entry[1].append(n)
            entry[2].append(n)
        if reshaped:
            self._full()
        else:  # the next start: the handles as they stand, the author's own names as the call left them
            for i in found:
                a, d = self.starts[i], self.dicts[i]
                if len(d) != self.lens[i]:
                    self._full()
                    break
                self.values[a:a + len(d)] = list(d.values())
        return [(h, sorted(ns), inp) for h, ns, inp in written.values()]  # named in a stable order

    def _by_name(self) -> dict:
        """`end`'s changes where a handle gained or lost a name, by each handle's names before."""
        found = {}
        for i, d in enumerate(self.dicts):
            a, k = self.starts[i], self.lens[i]
            before = dict(zip(self.names[a:a + k], self.values[a:a + k], strict=True))
            for n, v in before.items():
                if d.get(n, _MISSING) is not v:
                    found.setdefault(i, {})[n] = v
            for n in d.keys() - before.keys():
                found.setdefault(i, {})[n] = _MISSING
        return found


def _differing(now: list, was: list, lo: int, hi: int) -> list:
    """The positions in `[lo, hi)` where `now[p] is not was[p]`: halves compared whole in C (by
    identity first), and only a half that differs looked into (a few changes among thousands)."""
    if hi - lo <= 32:
        return [p for p in range(lo, hi) if now[p] is not was[p]]
    if _same(now, was) if hi - lo == len(now) else _same(now[lo:hi], was[lo:hi]):  # whole: no copies
        return []
    mid = (lo + hi) // 2
    return _differing(now, was, lo, mid) + _differing(now, was, mid, hi)


_chain = _chain_iterables.from_iterable
_CONTAINER = {list: 0, dict: 1, set: 2}
_COPY = (list.copy, dict.copy, set.copy)


def _same(a, b) -> bool:
    """`a == b`, items compared by identity first (C's rich compare), False where comparing
    raises (an item that is not the same object and compares as an array)."""
    try:
        return a == b
    except Exception:
        return False


def _put_back(v, held) -> None:
    if type(v) is list:
        v[:] = held
    else:
        v.clear()
        v.update(held)


def _refuse_sdk_writes(written, who) -> None:
    """A change the call made of the SDK's own state of a handle, undone (`_restore_sdk`), refused
    by name, facts only: the bake records what an object's methods journal (its nodes' values,
    the undrawn state it carries), not a change of the Python state the SDK keeps on it. What it
    cannot see: an SDK object a step reaches that the scene does not hold, and a change below the
    first level of a container."""
    for h, names, in_place in written:
        n = names[0]
        how = f"changes {n} of {h!r} in place" if n in in_place else f"sets {n} on {h!r}"
        raise UpdaterRefused(f"{who()} {how}, which the SDK keeps for the object itself; the bake does not record a "
                             "change of it from call to call.")


_STEP = threading.local()  # .fn: the updater running in a baked call


def _refuse_nested() -> None:
    """A baked call or `Do` runs one at a time: one begun inside another (from the code a
    step runs) would replace the running call's state, so it is refused before it touches it."""
    if getattr(_CALL, "family", None) is not None:
        raise RuntimeError("a baked call was begun while another runs: the bake runs one call at a time, and a "
                           "step does not begin another")


def _written(call, changes, origin, frame: int) -> dict:
    """`(id(node), prop) -> (node, components)` for each property the call wrote, each refused
    in the name of the updater whose step made its value (`origin`)."""
    out = {}
    for c, s in _before(call, changes):
        node = c.node
        key = (id(node), c.prop)
        out[key] = (node, _value(c, s, lambda k, key=key: origin(key, k), node, frame))
    return out


def _before(call, changes):
    """Each change the call made, with a reader of the property's value before the call (the
    source's; a value it does not serve is the traced read, which the value's refusal names),
    asked only where the change's value depends on it: an absolute setter does not read what
    it replaces."""
    def before(node, prop):
        s = call.reads.prop(node, prop)
        if s is None:
            s = tuple(node.read(prop, i) for i in range(node._prop(prop).components))
        return s

    for _, cs in changes:
        for c in cs:
            yield c, (lambda c=c: before(c.node, c.prop))


class _BakesOwn:
    """A call's read source, read as the bake's own, outside the node guard (`Node.base`
    refused inside a call): it reads what the bake holds, not what the step reaches."""

    def __init__(self, source):
        self.source = source

    def read(self, node, prop: str):
        return self._outside(self.source.read, node, prop)

    def serve(self, node, prop: str):
        serve = getattr(self.source, "serve", None)
        return None if serve is None else self._outside(serve, node, prop)

    def touched(self, h):
        """The source's `touched` (the reads' checkpoint, `Call.unanswered`), else None."""
        touched = getattr(self.source, "touched", None)
        return None if touched is None else touched(h)

    @staticmethod
    def _outside(fn, node, prop: str):
        from palladion.core.nodes import _STEPPING as STEPPING

        token = STEPPING.set(None)
        try:
            return fn(node, prop)
        finally:
            STEPPING.reset(token)


def _lowered(call) -> list:
    """`call.changes()` as the bake lowers them (`Call.lowered`)."""
    return call.lowered()


def _signatures(call) -> dict:
    """`(id(node), prop) -> what the call's change of it now gives` (each component a number,
    or the text of a value that varies), compared from step to step of one call to tell which
    updater made each value; a component that cannot be taken is new at every step."""
    out = {}
    with call.bakes_own():
        for c, s in _before(call, call.changes()):
            try:
                sig = tuple(x._shown() if running.varies(x) else float(x) for x in _components(c, s))
            except Exception:
                sig = tuple(object() for _ in range(c.node._prop(c.prop).components))
            out[(id(c.node), c.prop)] = sig
    return out


def _components(c, s) -> tuple:
    """A change's value at the end of the call: its target where it tweens to numbers
    (`updaters.Write.step`), else its value at progress 1 from the value before (`s()`)."""
    tween = c.tween
    if tween is not None and not isinstance(tween[1], running.Expr):
        target = tween[1]
        flat = np.ravel(np.asarray(target, dtype=object))
        if all(isinstance(x, (float, int, np.floating, np.integer)) and not isinstance(x, bool) for x in flat):
            return tuple(float(x) for x in flat)
    return tuple(c.value(1.0, tuple(s())))


def _value(c, s, fn_of, node, frame: int) -> tuple:
    """A change's value at the end of the call, as numbers (`_components`), refused where a
    component varies in the name of the updater that made it (`fn_of(component)`)."""
    vals = _components(c, s)
    out = []
    for k, x in enumerate(vals):
        fn = fn_of(k)
        if running.varies(x) and x.has_time:
            site = _site(fn)
            raise _diagnostic("BAKE_ANIMATED_READ", _animated_read(
                f"{_who_at(lambda: _updater_name(fn), site)} writes {c.prop} of {_node_text(node)} from "
                f"{x._shown()}, which reads {_reads_text(x)}", x), site)
        if running.varies(x):  # a runtime input, which no build gives as a number
            site = _site(fn)
            raise _diagnostic("RUNTIME_INPUT_READ",
                              f"{_updater_name(fn)} writes {c.prop} of {_node_text(node)} from a value that depends "
                              f"on a runtime input ({x._shown()}); a baked table holds numbers.", site)
        out.append(float(x))
    return tuple(out)


_WHY = threading.local()  # .why: the running call's source's reasons for what it did not serve (`_Working.why`)


class _Why(str):
    """Why the loop did not give a read (`_Working.why`), with its cause (`_REMEDIES`' key)."""

    def __new__(cls, text: str, cause: str):
        out = super().__new__(cls, text)
        out.cause = cause
        return out


# What a read refused as BAKE_ANIMATED_READ depends on, by its cause: the facts that follow
# "reads <what>, " (None: the reasons the loop gives say it), and the one remedy that builds,
# saying what it changes where it changes the scene's timing or what it draws.
_TIME_TRACKER = ("Read the time from a ValueTracker of its own, ValueTracker(time()) added to the scene, with "
                 "get_value()")
_REMEDIES = {
    "animated": ("a value another clip animates before or while the updater runs",
                 "Read the value with a ValueTracker's get_value() that no updater writes."),
    "box": ("a box or position of an object an animation moves",
            "Read a ValueTracker that the same animation moves, with get_value(), not the object's box or "
            "position."),
    "time": ("a value a step is not given as a number", _TIME_TRACKER + "."),
    "time-change": (None, "Read the time from a ValueTracker of its own, ValueTracker(time()) added to the scene, and "
                          "the rest of the value from ValueTrackers without the time, each with get_value(), and "
                          "compute the value from those reads as its expression does."),
    "written": (None, "Give the value a number where it follows what an updater writes (it then no longer follows "
                      "that write)."),
    "runtime": (None, "Give a number in place of the runtime input (the scene then no longer takes that input)."),
    "at-once": (None, "Put a Wait of one frame between that change and this call (it delays whichever of the two "
                      "comes second, and everything after it, by one frame)."),
    "between": (None, "Put a wait between the two animations (it delays the second, and everything after it, by "
                      "the wait's length)."),
    "frame0": (None, "Start that change a frame later, with a Wait of one frame before it (it delays that change, "
                     "and everything after it, by one frame)."),
    "entry": (None, "Start that animation a frame after the wait begins (it then starts, and ends, one frame "
                    "later)."),
    # where the value also follows the time, a call at the frame of a change after a wait reads it between two frames
    # again: a frozen wait makes no call (Manim CE 0.20.1: `Scene.should_update_mobjects` is False for a wait with
    # frozen_frame=True, and `CairoRenderer.play` freezes the frame in place of `play_internal`, whose after-loop
    # `update_mobjects(0)` it skips)
    "between-frozen": (None, "Put a frozen wait of one frame, Wait(1 / fps, frozen_frame=True), between the two "
                             "animations (it delays the second, and everything after it, by one frame, and no "
                             "updater runs in that frame: the scene's time moves on a frame that no dt reaches an "
                             "updater for, so one that adds up its dt falls a frame behind it for good; a plain "
                             "one-frame Wait would call it three times there)."),
    "merged": (None, "No form of a call at that frame that reads this value builds yet."),
    "merged-wait": (None, "Put a Wait of one frame between this call and the change after it at that frame (it delays "
                          "that change, and everything after it, by one frame)."),
    "merged-frozen": (None, "Put a frozen wait of one frame, Wait(1 / fps, frozen_frame=True), between this call and "
                            "the change after it at that frame (it delays that change, and everything after it, by "
                            "one frame, and no updater runs in that frame: the scene's time moves on a frame that no "
                            "dt reaches an updater for, so one that adds up its dt falls a frame behind it for good; "
                            "a plain one-frame Wait would call it three times there)."),
    "played": (None, "No form of this read builds yet."),
    "unproven": (None, "No form of this read builds yet."),
    "unplaced": (None, "Animate the value with a play on the timeline's own frames (a ValueTracker's animate)."),
    "undrawn": (None, "Add the object to the scene, so that the build draws it (an object with points then shows)."),
    "fade-write": (None, "Fade the object only where no updater writes its paint (the fade then leaves that paint "
                         "as the updater writes it)."),
}


def _cause(x=None, node=None, prop=None) -> str:
    """What a refused read depends on (`_REMEDIES`' key): the first reason the loop gave for
    what it reads (`_Working.why`), else the scene's time where `x` reads it and no property,
    else a value another clip animates."""
    from palladion.expr import leaves
    from palladion.ir.schema_fb import ExprOp as Op

    why = getattr(_WHY, "why", None) or {}
    keys, timed = [], False
    if node is not None:
        keys = [(id(node), prop)]
    elif x is not None:
        for leaf in leaves(x):
            t = getattr(leaf, "owner", None) if leaf.op == Op.Read else None
            if t is not None and getattr(t, "channel", None) == "property" and t.node is not None:
                keys.append((id(t.node), _prop_name(t.node, t.property)))
            elif leaf.op == Op.Read:
                return "box"
            timed = timed or leaf.op == Op.Time
    for k in keys:
        cause = getattr(why.get(k), "cause", None)
        if cause is not None:
            return cause
    return "time" if timed and not keys else "animated"


def _animated_read(head: str, x=None, node=None, prop=None, cause=None) -> str:
    """BAKE_ANIMATED_READ's message for a read `head` names ("<who> reads <what>"): what the value
    depends on, for its cause, the reasons the loop gave, and the one remedy for that cause."""
    cause = cause or _cause(x, node, prop)
    facts, _ = _REMEDIES[cause]
    why = _unserved_why(x, node, prop)
    if facts is None:
        facts, why = (why[len(", and "):], "") if why else (_REMEDIES["animated"][0], "")
    return f"{head}, {facts}{why}. {_remedy(cause)}"


def _remedy(cause: str) -> str:
    """The one remedy for `cause`. With serving off (`_SERVING`, Phase 1) only a remedy that
    builds without a served read is given; every other read has no form that builds, as on main."""
    if not _SERVING and cause not in _UNSERVED_REMEDIES:
        return _REMEDIES["unproven"][1]
    return _REMEDIES[cause][1]


# The remedies that build with serving off: each puts a number in place of what the value depends on.
_UNSERVED_REMEDIES = frozenset({"written", "runtime"})


def _unserved_why(x=None, node=None, prop=None) -> str:
    """Why the running call's source did not serve what `x` reads (or `prop` of `node`), as
    clauses to follow "a value another clip animates": empty where it gave no reason."""
    why = getattr(_WHY, "why", None)
    if not why or x is None and node is None:
        return ""
    if node is not None:
        keys = [(id(node), prop)]
    else:
        from palladion.expr import leaves
        from palladion.ir.schema_fb import ExprOp as Op

        keys = []
        for leaf in leaves(x):
            t = getattr(leaf, "owner", None) if leaf.op == Op.Read else None
            if t is not None and getattr(t, "channel", None) == "property" and t.node is not None:
                keys.append((id(t.node), _prop_name(t.node, t.property)))
    out = list(dict.fromkeys(why[k] for k in keys if k in why))
    return "".join(f", and {w}" for w in out)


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
                raise _diagnostic("BAKE_ANIMATED_READ", _animated_read(
                    f"{_who_at(who, site)} uses {self._shown()} as a number ({what}) while it steps, which reads "
                    f"{_reads_text(self)}", self), site)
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
    if x is not None:
        what = f"uses {x._shown()} as a number, in code it calls, while it steps, which reads {_reads_text(x)}"
    else:
        what = f"meets root I1's refusal while it steps ({_facts(e)})"
    return _diagnostic("BAKE_ANIMATED_READ", _animated_read(f"{_who_at(who, site)} {what}", x,
                                                            cause=None if x is not None else "animated"), site)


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


def _play_named(item) -> str:
    """A play as the author wrote it, for a refusal: its class, or an `.animate` chain on the object
    as the messages name objects (`Tracker['t'].animate.shift(...)`), or "the `.animate` play" where
    that object has no node to name."""
    if type(item).__name__ != "AnimationBuilder":
        return type(item).__name__
    node = getattr(item.mobject, "node", None)
    if node is None:
        return "the `.animate` play"
    return f"{_node_text(node)}.animate" + "".join(f".{n}(...)" for n, _, _ in item._calls)


def _node_text(node) -> str:
    return f"{node.type_name}[{node.key!r}]" if getattr(node, "key", None) else node.type_name


# -- the guards a baked call runs under -----------------------------------------------------

@contextlib.contextmanager
def _guards(who):
    """What a baked call may not do, each refused at the author's line: make or remove a
    mobject (`BAKE_MAKES_MOBJECT`), edit the updaters' schedule (`BAKE_EDITS_UPDATERS`, raised
    by `updaters._refuse_in_step`, which reads `_STEP`); and the latch (`_latching`)."""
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
                          f"{_who_at(who, site)} {what} while it steps; a package "
                          "has a fixed set of nodes.", site)

    def made(self, *args, **kwargs):
        refuse(f"makes a {class_name(self)}")

    def class_name(self) -> str:
        return type(self).__name__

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
        name = type(self).__name__
        if not _SERVING and not _not_a_play(self):  # Phase 1: no play beside the bake (`_refuse_beside_animation`)
            raise UpdaterRefused(f"{_who_at(who, site)} makes a {name} while it runs. The timeline is fixed when the "
                                 "scene is built, and a bake's call or a Do changes only Python state; in this build, a "
                                 "scene that runs its updaters in Python plays no animation, Add or Remove. No form of "
                                 "this builds yet.")
        raise UpdaterRefused(f"{_who_at(who, site)} makes a {name} while it runs; the timeline is fixed when the scene "
                             f"is built, and a bake's call or a Do changes only Python state. Put the {name} on the "
                             "timeline, between two children of the scene's root Sequential.")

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
        return _diagnostic("BAKE_MAKES_MOBJECT", f"{_who_at(who, site)} {what} "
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
        with _latching(who):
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
                      f"{_who_at(who, site)} calls {method} on {real!r} while it "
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


def _change_text(c, node, at_once: bool = False) -> str:
    """A clip in an author's terms: the animation (or, of no length, the change at once) of the
    property of the node, at the author's line."""
    what = "the change at once" if at_once else "the animation"
    return f"{what} of {c.prop.name} of {_node_text(node)} at {_where(c.site)}"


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


@dataclass(frozen=True)
class _Reach:
    """A property's reach (`_Working._reach`): `keys`, `(id(node), prop) -> (node, prop)` of
    every property it is a function of, its own included; `clips`, `((first frame, last
    frame), clip, node, origin)` of each of their clips (`_Fact`'s origin); `blocker`, the first thing it reads that is
    not a node property (a box, a world transform, a runtime input), or None; `timed`, whether it
    reads the scene's time."""

    keys: dict
    clips: list
    blocker: str | None
    timed: bool = False  # it reads the scene's time, which runs on between two frames


DO = "do"  # the phase of a `Do`'s call, beside the schedule's (`schedule.PHASES`)
# (the call's phase, the kind of the one write at its frame to what it reads) where a read is served (C3's ruling),
# each with the Manim CE 0.20.1 record that proves it: tests/parity/goldens/m1b_cloud.jsonl and m1b_cloud_wait065
# (cloud); tests/parity/generators/m1b_served_release.py's removal, presence and time_left (test_bake_served's
# RELEASE_REMOVAL, RELEASE_PRESENCE, RELEASE_TIME_LEFT_U and _DO); tests/parity/goldens/
# m1b_served_release_fade_apart.jsonl (fade_apart, fade_group_apart). Any other pair is refused ("unproven").
_PROVEN = {
    ("after_loop", "cleanup"),  # cloud, removal, fade_apart
    ("after_loop", "begin"),  # cloud, fade_apart, time_left
    ("after_loop", "body"),  # presence
    ("wait_entry", "cleanup"),  # cloud, removal, fade_apart
    ("wait_entry", "body"),  # presence
    ("frame", "begin"),  # cloud, fade_apart
    ("frame", "cleanup"),  # cloud
    ("do", "begin"),  # time_left (the code between the wait and the play)
}
_PAINT_OPACITY = ("fill_opacity", "stroke_opacity")  # a paint Manim's fade writes, which a node's opacity multiplies
_BODY = (CALL_UPDATER, BODY_RESUME, DO)
# Whether a read of a value anything animates (a traced updater's clip included) is served from
# the package without the bakes. Off for Phase 1 (main's ruling): such a read is refused as on
# main (`BAKE_ANIMATED_READ`); the serving below is the route back.
_SERVING = False


class _Working:
    """The loop's working values (`running.Source`): each property a bake wrote, as numbers,
    where no clip other than the bake writes it between that write and the frame (one does
    across the gap between two windows of its updaters: an animation, an instant edit); else
    its base where no such clip writes it at or before the frame; None (it varies with time)
    otherwise.

    **What it serves** (`serve`, asked where `read` gives None; the amendment's root `I1`
    exception, in its interim form): a property other clips animate, as the scene built
    without its bakes evaluates it (`_Evaluation`), at the frame being stepped. Only where
    the property's whole reach (its clips and base, and transitively each node property
    their expressions read: `_reach`) holds no key a bake writes, nothing the walk cannot
    follow as a property (a box, a world transform, a runtime input), and only at a call
    whose value is known from whole frames (`_at`): calls on the object at a frame's own
    calls and the wait's entry read the frame's value at its start ("right"); the calls
    before the boundary's body (a finish's resume, the after-loop call) and the body's (a
    `Do`, an item's call) read the value just before the frame's instant ("left"), which is
    the frame's where nothing in the reach starts or is set at once there, else the frame
    before's where nothing in the reach moves between the two, and the reach does not read
    the scene's time, which runs on between them. A play's clean-up at the instant (a
    remover's presence step: `CLEANUP`) comes before the after-loop call and the body: those
    read the value after it, the frame's, where nothing else changes there. Where the frame
    holds several writes to the reach (or a finish or clean-up where the call is a finish's
    resume, among the play's finishes), no call there is served (C3's ruling); a play that
    begins or ends on the object read there is one of those writes (`_object_edges`). A scene
    that bakes plays nothing (`_refuse_beside_animation`), and serving is off for Phase 1
    (`_SERVING`): what follows is the route back. A read the nodes do not answer, of an object a
    play touches or of a tracker's position, is refused at the call's checkpoint
    (`callform.Call.unanswered`, asking `touched`). Every served read is logged (`log`), for
    `verify` and for the loop's check that no bake writes into a served reach (`_Loop.run`).
    Its successor is the stage's read table under Y, whose rows these are a subset of.

    **What a read is judged by** (`_fact`): a property no bake writes, by the completed
    compile without the bakes (`_Compiled`): the clips the package has (presence's and the
    freeze's among them) and the base it holds, so a reach is what the package's value of the
    property depends on; a node that compile does not emit, by the live node. **Paint**: a
    fill or stroke opacity is read as Manim's faded copy reports it: the node's own times the
    opacity of the node and of each node above it in the tree the package draws (`_opacities`;
    a fade writes the node's opacity, which multiplies what the node draws, where Manim's fade
    writes the paint itself). Only a paint a bake writes under an opacity that varies is not
    given (Manim's fade rewrites that paint in the frame, so the step's own value is not what
    it reads)."""

    def __init__(self, compiler, compiled=None):
        self.compiler = compiler
        self.compiled = compiled  # the completed compile without the bakes (`_Compiled`), or None
        self.values: dict = {}  # (id(node), prop) -> components
        self.last: dict = {}  # (id(node), prop) -> the frame of the bake's last write of it
        self.after: dict = {}  # (id(node), prop) -> where that write stood among its frame's instants
        self.frame = 0
        # where the call running stands among the frame's instants (`_Loop.run`): BEFORE or AFTER
        # them all, the root child index of a `Do`, or ("body", indices) for a call an item makes
        # at the instant (`AddUpdater(..., call_updater=True)`, `ResumeUpdating`) under Manim's clock
        self.side = BEFORE
        self.reader = None  # what the call running is, for a refusal of an order not known
        self._spans: dict = {}  # (id(node), prop) -> the frames of each clip other than the bake's
        self._instants: dict = {}  # (id(node), prop) -> those frames, each clip's root child and the clip
        self.phase = FRAME  # the release's call site of the call running (`schedule.PHASES`, or `DO`)
        self.evaluation = None  # what serves (`_Evaluation`); None: nothing is served
        self.positions: dict = {}  # id(node) -> (node, its position in the evaluated package)
        self.written: dict = {}  # the keys a bake has written so far (`_Loop.writers`)
        self.why: dict = {}  # (id(node), prop) -> why the running call was not served it, for its refusal
        self.log: dict = {}  # (node position, prop, frame, phase, side) -> `Served`
        self.reads: dict = {}  # (id(node), prop) -> (node, prop, first frame served, reader, reach keys)
        self._reaches: dict = {}
        self._live: dict = {}  # (id(node), prop) -> its `_Fact` from the live node
        self._asked = None
        self._sized = False

    def write(self, node, prop: str, value: tuple, frame: int) -> None:
        key = (id(node), prop)
        self.values[key], self.last[key], self.after[key] = value, frame, self.side

    def touched(self, h):
        """The first play that touches `h`'s family (a play on `h`, on an object in its family, or
        on one whose family holds it: `_touching`), else None (and with no compile, which plays nothing)."""
        if self.compiler is None:
            return None
        got = _touching(self.compiler)
        stack = [h]
        while stack:
            x = stack.pop()
            hit = got.get(id(x))
            if hit is not None and hit[0] is x:
                return hit[1]
            stack.extend(getattr(x, "_submobjects", ()))  # a node (a tracker's raw box read) holds none
        return None

    def read(self, node, prop: str):
        got = self._read(node, prop)
        if got is None or prop not in _PAINT_OPACITY:
            return got
        for n in self._opacities(node):
            o = self._read(n, "opacity")
            if o is None:
                key = (id(node), prop)
                if key in self.values:
                    self.why[key] = _Why(f"a fade changes the opacity of {_node_text(n)}, which multiplies the {prop} "
                                         "an updater's step writes there, and Manim's fade rewrites that paint itself "
                                         "in the frame, so the step's own value is not the one Manim reads",
                                         "fade-write")
                return None
            got = (got[0] * o[0], *got[1:])
        return got

    def _read(self, node, prop: str, live: bool = False):
        key = (id(node), prop)
        got = self.values.get(key)
        if got is not None:
            last = self.last[key]
            if self._written_between(node, prop, last, self.frame) or \
                    self._instant_between(node, prop, last, self.after[key], self.frame, self.side):
                return None
            return got
        f = self._fact(node, prop, live)
        for fr, _, _ in f.clips:
            if isinstance(fr, Exception):  # a check that cannot read its frames does not pass
                raise fr
        if any(fr[0] <= self.frame for fr, _, _ in f.clips):
            return None  # a clip writes it by this frame: it varies
        b = f.base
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

    def _opacities(self, node) -> list:
        """`node` and each node above it in the tree the package draws that has an opacity: the
        factors of what `node` paints, as Manim's faded copy reports them in its paint."""
        from palladion.core.nodes import Prop

        out, n = [], node
        while n is not None:
            if isinstance(getattr(type(n), "opacity", None), Prop):
                out.append(n)
            n = self.compiled.parent(n) if self.compiled is not None else n.parent
        return out

    def _fact(self, node, prop: str, live: bool = False) -> _Fact:
        """`prop` of `node` as the completed compile without the bakes has it, else (or with
        `live`) as the live node has it (the class's docstring). A property a bake writes is
        `live`'s where its own clips are asked: the compile without the bakes may hold it with a
        freeze the package, where the bake's clip is stepped, does not."""
        got = None if self.compiled is None or live else self.compiled.fact(node, prop)
        if got is not None:
            return got
        key = (id(node), prop)
        got = self._live.get(key)
        if got is None:
            from palladion.core.nodes import UNSET

            clips = []
            for c in node.clips(prop):
                try:
                    fr = _frames(self.compiler, c.interval, _clip_text(c, node))
                except UpdaterRefused as e:
                    fr = e
                clips.append((fr, c, _origin(fr)))
            stored = node.stored(prop)
            got = self._live[key] = _fact_of(UNSET[node._prop(prop).pid] if stored is None else stored,
                                             tuple(clips))
        return got

    def serve(self, node, prop: str):
        """`prop` of `node` as the package without the bakes evaluates it for the running call
        (the class's docstring), or None, with the reason in `why`; a paint composed with the
        opacities above it. Off (`_SERVING`): None, so a read of a value anything animates is
        refused as on main."""
        if not _SERVING:
            return None
        if prop not in _PAINT_OPACITY:
            return self._serve(node, prop)
        key = (id(node), prop)
        if key in self.values or key in self.written:
            return None  # a bake writes it: `read`'s, or nothing
        opacities = self._opacities(node)
        merged = self._merged_factors(node, prop, opacities)
        if merged is not None:
            self.why[key] = _Why(*merged)
            return None
        got = self._read(node, prop) or self._serve(node, prop)
        if got is None:
            return None
        for n in opacities:
            o = self._read(n, "opacity") or self._serve(n, "opacity")
            if o is None:
                why = self.why.get((id(n), "opacity"))
                text = f"it is drawn times the opacity of {_node_text(n)}" + (f", and {why}" if why else "")
                self.why[key] = _Why(text, getattr(why, "cause", "animated"))
                return None
            got = (got[0] * o[0], *got[1:])
        return got

    def _merged_factors(self, node, prop: str, opacities: list):
        """`_merged_why` over the paint's reach and every opacity's above it together: each
        factor is served at its own frame, so writes to two factors at one instant (a fill's
        animation ending as a fade begins) are an instant of several writes to the product,
        though neither factor's own reach holds two. None where that cannot be judged here (a
        factor the bake writes, or whose reach is refused: each factor's own serve says why)."""
        if self.evaluation is None or not opacities:
            return None
        keys, clips, timed = {}, [], False
        for n, p in [(node, prop), *((o, "opacity") for o in opacities)]:
            if (id(n), p) in self.values or (id(n), p) in self.written:
                continue
            try:
                r = self._reach(n, p)
            except UpdaterRefused:
                return None
            for kk, v in r.keys.items():
                keys.setdefault(kk, v)
            clips.extend(c for c in r.clips if c not in clips)
            timed = timed or r.timed
        return self._merged_why(_Reach(keys, clips, None, timed), node)

    def _serve(self, node, prop: str):
        if self.evaluation is None:
            return None
        key = (id(node), prop)
        if key in self.values or key in self.written:
            return None  # a bake writes it: its working value or nothing
        held = self.positions.get(id(node))
        pos = held[1] if held is not None and held[0] is node else None
        if pos is None:
            self.why[key] = _Why(f"this build does not find {_node_text(node)} among the nodes the scene draws",
                                 "undrawn")
            return None
        try:
            reach = self._reach(node, prop)
        except UpdaterRefused as e:  # a clip of the reach the bake cannot place on the frames: not served
            self.why[key] = _Why(str(e).rstrip("."), "unplaced")
            return None
        if reach.blocker is not None:
            self.why[key] = _Why(f"its value follows {reach.blocker}, which a step is not given as a number",
                                 "runtime" if reach.blocker == "a runtime input" else "box")
            return None
        hit = next((k for k in reach.keys if k in self.written), None)
        if hit is not None:
            n, p = reach.keys[hit]
            self.why[key] = _Why(f"its value follows {p} of {_node_text(n)}, which an updater's step writes", "written")
            return None
        self._asked = key
        at = self._at(reach, node)
        if at is None:
            return None
        if not self._sized:  # the build, at the first value it gives
            n = self.evaluation.nodes()
            if n != len(self.positions):
                raise RuntimeError(f"internal: the scene built without its bakes has {n} nodes, and its compile "
                                   f"emitted {len(self.positions)}")
            self._sized = True
        got = self.evaluation.value(pos, prop, at)
        if got is None:
            self.why[key] = _Why(f"the scene's evaluation gives no {prop} of {_node_text(node)} at frame {at}",
                                 "animated")
            return None
        side = "right" if at == self.frame and self.phase in (FRAME, FIRST_FRAME, WAIT_ENTRY) else "left"
        self.log.setdefault((pos, prop, self.frame, self.phase, side),
                            Served(pos, _node_text(node), prop, self.frame, self.phase, side, at, got))
        self.reads.setdefault(key, (node, prop, self.frame, self.reader, reach.keys))
        return got

    def _at(self, reach: _Reach, node=None):
        """The frame whose value at its start the running call reads, given the reach (its clips,
        `((first, last), clip, node, origin)`, and whether it reads the scene's time), or None with
        the reason (the class's docstring). A frame's own calls stand after every write there. At an
        instant where Manim makes several writes the reach follows (`_instant`: a merged presence
        step's, two or more of the reach's, or a finish or clean-up where the call is a finish's
        resume, which stands among the play's finishes), no call is served, a frame's own included
        (C3's rulings). Else the
        one write's place is known: a play's clean-up (`CLEANUP`) and finish before the calls after
        its loop, the body's changes (`BODY`) after them and before the body's own calls, and the
        next play's begin (`BEGIN`) after the body."""
        k, phase = self.frame, self.phase
        merged = self._merged_why(reach, node)
        if merged is not None:
            return self._unserved(*merged)
        got = self._one_write(reach)
        writes = self._instant(reach) if got is not None else ()
        if writes and (phase, writes[0][0]) not in _PROVEN:  # served only beside a write a release record proves
            return self._unserved(f"at frame {k} Manim makes a write to what it follows ({writes[0][1]}), and this "
                                  "build has no release record of a call where this one stands beside such a write",
                                  "unproven")
        return got

    def _one_write(self, reach: _Reach):
        """`_at`'s frame where at most one write at the running call's frame reaches what it reads."""
        k, phase = self.frame, self.phase
        if phase in (FRAME, FIRST_FRAME):
            return k
        starts = [(c, n) for (a, b), c, n, _ in reach.clips if a == k < b]
        cleanups = [(c, n) for (a, b), c, n, o in reach.clips if a == b == k and o == CLEANUP]
        instants = [(c, n, o) for (a, b), c, n, o in reach.clips if a == b == k and o != CLEANUP]
        if phase == WAIT_ENTRY:
            # A deviation from C3's phase rule, accepted by C3: a value set at once at k is served here (only an
            # animation starting at k is refused), since the wait's entry call follows the body's sets, so right(k)
            # is the value there (the read table's row 7 at E).
            if starts:
                return self._unserved(f"{_change_text(*starts[0])} starts at frame {k}, after the wait's entry call "
                                      "there", "entry")
            return k
        body = [(c, n) for c, n, o in instants if o == BODY]
        if phase in _BODY and body:
            return self._unserved(f"{_change_text(*body[0], True)} at frame {k}, and this build does not know "
                                  "whether this call comes before that change or after it", "at-once")
        later = [*starts, *((c, n) for c, n, _ in instants)]
        if cleanups or not later:  # the one write comes before this call (a clean-up, a finish), or none is there
            return k
        first = later[0]
        at_once = not starts
        if k == 0:
            return self._unserved(f"{_change_text(*first, at_once)} changes it at frame 0, and the scene has no "
                                  "frame before that", "frame0")
        moving = [(c, n) for (a, b), c, n, _ in reach.clips if a < k < b]
        if moving:
            return self._unserved(f"at frame {k} {_change_text(*moving[0])} is moving and "
                                  f"{_change_text(*first, at_once)} changes it, and this call stands between "
                                  "the two", "between-frozen" if reach.timed and phase != DO else "between")
        if reach.timed:  # the time runs on from frame k - 1 to the instant: the value just before it is neither's
            return self._unserved(f"it follows the scene's time, which runs on from frame {k - 1} to frame {k}, and "
                                  f"{_change_text(*first, at_once)} changes it at frame {k}, so the value just "
                                  "before that change is the value at neither frame", "time-change")
        return k - 1

    def _merged_why(self, reach: _Reach, node=None):
        """`(why, cause)` where the running call stands at an instant of several writes to what
        `reach` follows (`_instant`), or is a finish's resume at a clean-up of it; else None
        (`_at`'s docstring). A play that begins or ends on `node`, the object read, there is one
        of those writes though its reach holds nothing it writes (C3's ruling: Manim's play
        rewrites its whole object from its copies at its begin and its finish), counted once
        whatever it writes in the reach (`_object_edges`)."""
        k, phase = self.frame, self.phase
        writes = self._instant(reach)
        many = len(writes) > 1 or any(isinstance(c, _Merged) for (a, b), c, _, _ in reach.clips if a == b == k)
        if not many:  # the object's own plays at k count toward several writes
            extra = self._object_edges(reach, node)
            if len(writes) + len(extra) > 1:
                many = True
                writes = sorted(writes + extra, key=lambda w: _RANK.get(w[0], len(_RANK)))
        if phase in (FRAME, FIRST_FRAME):
            # A frame's own calls stand after every write there (`update_to_time` in the play's frame loop, Manim
            # CE 0.20.1, scene/scene.py:1366-1367, after `begin_animations`, 1327-1331), but at an instant of several
            # writes the frame this build draws is not known to be Manim's (C3's ruling: an Add at a replacement's
            # clean-up is drawn otherwise), so such a call is refused as the others are, with no form known to build.
            if many:
                labels = "; ".join(label for _, label in writes)
                what = f"{len(writes)} writes in turn" if len(writes) > 1 else "a write"
                return (f"at frame {k} Manim makes {what} to what it follows ({labels}), and this call is that "
                        "frame's own; this build runs no frame's call at a frame of several writes, since the frame "
                        "it draws there may not be the one Manim draws", "merged")
            return None
        if many or (phase == FINISH_RESUME and any(g == CLEANUP for g, _ in writes)):
            labels = "; ".join(label for _, label in writes)
            what = f"{len(writes)} writes in turn" if len(writes) > 1 else "a write"
            where = "among them" if many else "among the play's finishes and clean-ups there"
            runs = ("this build runs no call between two writes at one frame" if len(writes) == 2 else
                    "this build runs no call among several writes at one frame" if many else
                    "this build runs no finish's call where a clean-up at that frame writes what it follows")
            # a wait parts the two where one write comes before the call and one after it (it builds: the tests'
            # back-to-back and re-added scenes); else no form is known to build
            gs = sorted((g for g, _ in writes), key=lambda g: _RANK.get(g, len(_RANK)))
            parted = len(gs) == 2 and None not in gs and gs[0] == CLEANUP and (
                gs[1] != CLEANUP if phase == AFTER_LOOP else phase in _BODY and gs[1] == BEGIN)
            cause = ("merged-frozen" if reach.timed and phase != DO else "merged-wait") if parted else "merged"
            return (f"at frame {k} Manim makes {what} to what it follows ({labels}), and this call stands "
                    f"{where}; {runs}", cause)
        return None

    def _object_edges(self, reach: _Reach, node) -> list:
        """`_instant`'s writes for each play that begins or ends at the running call's frame on
        `node` (its subjects or a node above it: `_play_edges`) and writes nothing the reach
        follows there: the reach's writes are each play's own, so a play is counted once."""
        if node is None or self.compiler is None:
            return []
        from .updaters import _play

        k, out = self.frame, []
        edges = self.__dict__.get("_leaf_edges")
        if edges is None:
            edges = self._leaf_edges = _play_edges(self.compiler, leaves=True)
        items = set()  # the plays whose writes the reach holds at k, by identity: each counted there already
        for (a, b), c, _, _ in reach.clips:
            it = self.item_of(c) if k in (a, b) else None
            if it is not None and not _is_group(it):  # a group's clip may be any branch's: its own edge
                items.add(id(it))
        for it, ids, a, b in edges.get(k, ()):
            if id(node) not in ids or id(it) in items:
                continue
            what = f"{_play(it)} at {_where(it.site)}"
            out.append((BEGIN, f"the start of {what}") if a == k < b else (CLEANUP, f"the end of {what}") if a < k
                       else (None, f"{what}, at once"))
        return out

    def item_of(self, clip):
        """The timeline item whose write `clip` is: the completed compile's (`_Compiled.item`) for a
        clip of its facts, else this compile's (`_item_of`); None for a merged write."""
        if isinstance(clip, _Merged):
            return None
        got = self.compiled.item(clip) if self.compiled is not None else None
        return got if got is not None else _item_of(self.compiler, clip.interval)

    def _instant(self, reach: _Reach) -> list:
        """The writes Manim makes at the running call's frame k to what the reach follows, each
        `(group, what it is)`: `group` where it stands among the frame's writes (`CLEANUP`: a
        play's finish or clean-up; `BODY`; `BEGIN`). Every write a merged presence step holds is
        one."""
        k, out = self.frame, []
        for (a, b), c, n, o in reach.clips:
            name = f"{c.prop.name} of {_node_text(n)}"
            if a == b == k and isinstance(c, _Merged):
                out.extend((origin, f"{label} ({name})") for origin, label in c.events)
            elif a == b == k:
                out.append((o, _change_text(c, n, True) + (" (a clean-up)" if o == CLEANUP else "")))
            elif a == k < b:
                out.append((BEGIN, f"the start of {_change_text(c, n)}"))
            elif a < k == b:
                out.append((CLEANUP, f"the end of {_change_text(c, n)}"))
        return sorted(out, key=lambda w: _RANK.get(w[0], len(_RANK)))  # in Manim's order (stable within one)

    def _unserved(self, why: str, cause: str):
        self.why[self._asked] = _Why(why, cause)
        return None

    def _reach(self, node, prop: str):
        """What `prop` of `node` is a function of, as the package depends on it (`_fact`): its
        clips and base and, transitively, every node property their expressions read (`_Reach`).
        A step clip is never in it: in a scene with a Python stepped bake every updater bakes,
        and its clips are not written while the loop runs."""
        key = (id(node), prop)
        got = self._reaches.get(key)
        if got is not None:
            return got
        keys: dict = {}
        clips: list = []
        blocker, timed = None, False
        stack = [(node, prop)]
        while stack:
            n, p = stack.pop()
            if (id(n), p) in keys:
                continue
            keys[(id(n), p)] = (n, p)
            f = self._fact(n, p)
            if f.step is not None:
                raise RuntimeError(f"internal: {_clip_text(f.step, n)} is a step clip in the reach of a read the bake "
                                   "serves, in a scene whose updaters all bake")
            for fr, c, origin in f.clips:
                if isinstance(fr, Exception):  # a clip the bake cannot place on the frames
                    raise fr
                clips.append((fr, c, n, origin))
            blocker = blocker or f.blocker
            timed = timed or f.timed
            stack.extend(f.reads)
        got = self._reaches[key] = _Reach(keys, clips, blocker, timed)
        return got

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


def _is_group(item) -> bool:
    """Whether `item` holds other items (a `Parallel`, an `AnimationGroup`, a `Succession`): a clip
    resolved to it may be any of theirs."""
    return bool(getattr(item, "items", None))


def _play_edges(compiler, leaves: bool = False) -> dict:
    """frame -> `[(item, ids of the nodes it changes)]` for each play that begins or ends
    there, or puts its subjects on or off the screen at once there (its subjects' nodes and
    every node beneath them). With `leaves`, a group's members alone, not the group too: one
    edge a play, where a group's begins or ends with its member's."""
    got: dict = {}
    for it in compiler.items:
        if _not_a_play(it) or leaves and _is_group(it):
            continue
        try:
            a, b = _frames(compiler, it, f"{type(it).__name__} at {_where(it.site)}")
        except UpdaterRefused:
            continue
        ids, stack = set(), list(it.subjects())
        while stack:
            n = stack.pop()
            if id(n) not in ids:
                ids.add(id(n))
                stack.extend(n.children)
        if not ids:
            continue
        for f in {a, b}:
            got.setdefault(f, []).append((it, ids, a, b))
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


def _run_places(p: _Plan) -> dict:
    """`id(run)` -> the head of its calls' place in the entropy stream's key: `("run", the
    handle, the run's position among the handle's runs)`, the handle by its node's key where
    the author gave one (`key:<key>#<n>`, n counting the nodes before it with that key), else
    by its node's index (`node:<i>`, `_node_index`). Not the run's position in the schedule,
    which an updater added to another handle moves."""
    seen: dict = {}
    marks: dict = {}
    for i, node in enumerate(p.by_index):
        key = getattr(node, "key", None)
        if key is not None:
            marks[id(node)] = f"key:{key}#{seen.get(key, 0)}"
            seen[key] = seen.get(key, 0) + 1
        else:
            marks[id(node)] = f"node:{i}"
    out, local = {}, {}
    for r in p.runs:
        node = getattr(r.handle, "node", None)
        who = marks.get(id(node), f"node:{p.nodes.get(id(node))}")
        n = local.get(who, 0)
        local[who] = n + 1
        out[id(r)] = ("run", who, n)
    return out


def _callable_name(fn) -> str:
    """A Do's callable's qualified name, the same in every process: a partial's innermost
    function's, else its own, else its class's (a callable instance). Never its repr, which
    holds the object's address."""
    import functools

    while isinstance(fn, functools.partial):
        fn = fn.func
    name = getattr(fn, "__qualname__", None)
    if isinstance(name, str):
        return name
    return type(fn).__qualname__


def _do_places(p: _Plan) -> dict:
    """`id(do)` -> its place in the entropy stream's key: `("do", its callable's qualified
    name, its position among the plan's Dos with that name)`. Not its place on the timeline,
    which a play or a wait inserted before it moves; lambdas share one name."""
    out, seen = {}, {}
    for d in p.dos:
        name = _callable_name(d.fn)
        n = seen.get(name, 0)
        seen[name] = n + 1
        out[id(d)] = ("do", name, n)
    return out


class _Loop:
    """The first builder run's loop over a bake scene (the module's docstring)."""

    def __init__(self, compiler, p: _Plan):
        self.compiler, self.p = compiler, p
        self.working = _Working(compiler, getattr(_RECORDING, "compiled", None))
        self.builder = Builder(self.working, self._targets, p.handles)
        self.builder.per_frame = True
        self.plays: list = []
        self.current = None
        self.history: dict = {}  # (id(node), prop) -> {frame: components at the frame's end}
        self.writers: dict = {}  # (id(node), prop) -> {run index}
        self.sites: dict = {}  # (id(node), prop) -> the last writer's site
        self.overlaps: dict = {}  # (id(node), prop) -> (frame, refusal): another clip writes it there
        self.window_of: dict = {}  # (id(node), prop) -> the window of the run that last wrote it
        w = self.working
        w.written = self.writers
        w.evaluation = getattr(_RECORDING, "evaluation", None)
        if w.evaluation is not None:
            order = w.evaluation.order
            w.positions = {id(n): (n, i) for i, n in enumerate(order)}
            c = w.compiled
            w.evaluation.wanted = {i for i, n in enumerate(order)
                                   if (c.varies(n) if c is not None else
                                       n.clips() or any(_varies(v) for v in n.stated_properties().values()))}

    def run(self) -> Samples:
        p, sched = self.p, self.p.sched
        index = self.index = {id(r): i for i, r in enumerate(p.runs)}
        self.place = {**_run_places(p), **_do_places(p)}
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
        for k in range(last + 1):
            self.working.frame = k
            calls = [rc for rc in sched.frame_calls(k, windows) if self._due(rc[1])]
            cut = next((j for j, (_, c) in enumerate(calls)
                        if c.side == "after" or c.phase == "first_frame"), len(calls))
            self._calls(calls[:cut], index, k, BEFORE)
            for d in dos.get(k, ()):  # among the frame's instants, in the timeline's order
                self.working.side, self.working.reader = _root_index(self.compiler, d), d._text()
                self.working.phase = DO
                self.builder.run_do(d, k, self.place[id(d)], "")  # its place names it, not its frame
            self._calls(calls[cut:], index, k, AFTER)
            self.builder.settle(k)
            for key, v in self.working.values.items():
                self.history.setdefault(key, {})[k] = v
        for _, refusal in self.overlaps.values():  # the step clip holds its value over the whole window
            raise refusal
        self._refuse_served_cycle()
        for left in self.pending.values():
            for c in left:
                raise UpdaterRefused(f"{c.verb} at {_where(c.site)} could not run {_updater_name(c.fn)} at its line, "
                                     f"since it reads a value only the scene's run gives ({c.why}), and the updater "
                                     "is not attached when the scene starts, where a bake would make the call.")
        return self._samples()

    def _refuse_served_cycle(self) -> None:
        """A value served to a step (`_Working.serve`) whose reach holds a key a bake wrote at
        any frame of the loop, refused by name: what the package evaluates there follows the
        bake's own writes, which the build without the bakes did not have."""
        for node, prop, k, reader, keys in self.working.reads.values():
            hit = next((key for key in keys if key in self.writers), None)
            if hit is None:
                continue
            n, p = keys[hit]
            site = self.sites.get(hit)
            by = f"an updater's step writes{' at ' + _where(site) if site else ''}"
            follows = (f"which {by} too" if hit == (id(node), prop) else
                       f"and that value follows {p} of {_node_text(n)}, which {by}")
            raise _diagnostic("BAKE_ANIMATED_READ",
                              f"{reader or 'an updater call'} reads {prop} of {_node_text(node)} at frame {k}, a value "
                              f"an animation changes, {follows}: the scene does not show the value read once the "
                              f"step writes. {_remedy('written')}", site)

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
        def at(c):  # a call an item makes at the instant stands where that item stands among the boundary's
            if c.side is not None or c.phase not in (CALL_UPDATER, BODY_RESUME):
                return side
            return ("body", (c.maker,) if c.maker is not None else self._body_items(k))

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
            self.working.phase = c.phase
            if c.bound is not run.handle:  # refused before the call runs: nothing is read or served on a copy
                from .updaters import _play

                play = getattr(c.bound, "play", None)
                what = "a play" if play is None else f"{_play(play)} at {_where(getattr(play, 'site', None))}"
                raise UpdaterRefused(f"{_updater_name(steps[0][0])} is called at frame {k} on the copy of "
                                     f"{run.handle!r} that {what} animates (Manim runs the updaters of an object a "
                                     "play animates on that play's copies of it), and this build does not run a "
                                     "step on an animation's copy. Take the updater off the object for that play: "
                                     "RemoveUpdater before it and AddUpdater after it (this also changes what Manim "
                                     "draws: the object stops following during that play).")
            self.current = (run, k)
            # the key's frame part: the call's frame less its run's first frame, both solved on the
            # frame grid (whole frames: no rounding of the bake's own), so a play or a wait before
            # the run moves none of its draws
            # the place's side: the frame's side of its instants, or, for a call an item makes at
            # the instant (an attachment's), "body" alone: the item's root child index orders the
            # calls (`at`), and an item inserted before it would move it; the occurrence keeps
            # two such calls at one place apart
            where = at(c)
            tag = "body" if isinstance(where, tuple) and where[0] == "body" else repr(where)
            writes = self.builder.call(run.handle, steps, k, self.place[id(run)] + (tuple(repr(g.key) for g in group),
                                                                                    tag),
                                       k - self.frames[index[id(run)]][0])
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

    def _ends_the_item_before(self, f: int) -> bool:
        """Whether the current run's calls at frame `f` all end the item before the one that
        begins there (an after-loop's or a finish's, `AFTER_LOOP`, `FINISH_RESUME`): Manim makes
        them before that item's begin, which starts from what they wrote."""
        from .schedule import AFTER_LOOP, FINISH_RESUME

        calls = self.p.sched.calls(self.current[0], f)
        return bool(calls) and all(c.phase in (AFTER_LOOP, FINISH_RESUME) for c in calls)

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
            if a == f1 and a < b and self._ends_the_item_before(f1):
                continue  # starting where the window's last calls end the item before: the item begins from them
            # raised from the first frame they share, after that frame's other refusals
            self.overlaps.setdefault(key, (max(a, k), UpdaterRefused(
                f"{_updater_name(fn)} writes {key[1]} of {_node_text(node)} at frames {k} to {f1}, and the item at "
                f"{_where(c.site)} writes it at frames {a} to {b}: two writers of one property in one frame. Move "
                "the item outside the updater's window.")))
            break
        if k == f0:
            return
        before = self.working._read(node, key[1], live=True)  # its own value: not composed, its clips the package's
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
        self._refuse_merged_write(targets, origin, k)

    def _refuse_merged_write(self, targets, origin, k: int) -> None:
        """A write by a baked call at frame `k`, an instant where Manim makes several changes
        (two or more plays begin, end or put something on or off the screen there), of a node
        one of those plays changes there, its own object's included: the call stands among
        those changes in an order this build does not follow. Refused by name
        (`BAKE_LIVE_OBJECT_WRITE`). Another object's write within a play's frames is
        `_refuse_live_object`'s, and a write while a play holds the call's own object
        `_refuse_held`'s, both raised first; a call whose writes touch none of them runs as it
        does everywhere else."""
        edges = self._edges().get(k, ())
        if len(edges) < 2 or not targets:
            return
        from .updaters import _play

        for (nid, prop), node in targets.items():
            for it, ids, _, _ in edges:
                if nid in ids:
                    fn = origin((nid, prop))
                    raise _diagnostic("BAKE_LIVE_OBJECT_WRITE",
                                      f"{_updater_name(fn)} writes {prop} of {_node_text(node)} at frame {k}, where "
                                      f"Manim makes {len(edges)} changes in turn, {_play(it)} at {_where(it.site)} "
                                      f"changing {_node_text(node)} among them, and this call stands among them in an "
                                      "order this build does not follow. No form of this write builds yet.",
                                      _site(fn))

    def _edges(self) -> dict:
        got = self.__dict__.get("_edges_by")
        if got is None:
            got = self._edges_by = _play_edges(self.compiler)
        return got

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
        served = sorted(self.working.log.values(), key=lambda v: (v.frame, v.node, v.prop, v.phase, v.side))
        return Samples(tuple(tracks), tuple(served))


def _varies(v) -> bool:
    """Whether a stored property value holds an expression (a base that is not a constant)."""
    if isinstance(v, running.Expr):
        return True
    return isinstance(v, (tuple, list)) and any(_varies(x) for x in v)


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


__all__ = ["Builder", "NOTHING", "Samples", "Served", "Track", "Verification", "accept", "compiled", "forced",
           "provide", "record", "scene_seed", "seed_generators", "verify"]

# a dataclass's fields are read by the runner's hand-over (stage 2)
_FIELDS = tuple(f.name for f in dataclasses.fields(Track))
