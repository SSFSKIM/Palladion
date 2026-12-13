"""Manim's updaters as step clips (C3 AD7, AD13; V5's updater emitter, head 1: the default
frame clock).

A Manim updater, `fn(m)` or `fn(m, dt)`, attached to a handle, becomes V1's step clips
(`Node.step`) on the properties it writes: the build iterates each once a frame and bakes
it. Where it is attached on the timeline (C3's ruling):

- **On the handle, the scene's start.** Manim's names on the handle (`add_updater`,
  `remove_updater`, `clear_updaters`, `suspend_updating`, `resume_updating`) are edits of
  the object before time runs, wherever the script writes them, applied in the script's
  order: Manim's list as it stands before the first play. A removal there undoes only an
  attachment made there.
- **During the scene, a timeline item.** `AddUpdater(mob, fn, index=None,
  call_updater=False)`, `RemoveUpdater(mob, fn)` and `ClearUpdaters(mob, recursive=True)`
  (`ITEMS`: Manim's method in capitals, the handle first, then Manim's own arguments) are
  leaves of length 0 that write no clip, put nothing on or off the screen and suspend
  nothing. They stand only between children of the scene's root `Sequential`. An
  `AddUpdater` starts its span at the next child of positive length, a removal ends it at
  the previous one. Suspending and resuming during the scene (`SuspendUpdating`,
  `ResumeUpdating`) are a later head's.

An attachment's window runs from the scene's start or an `AddUpdater` to a removal or the
scene's end. Manim calls no updater of an object off its scene lists, which shows only in a
write that membership can change: a stateful one (its step reads its own previous value,
the frame period or state kept in Python, or it advances that state) or a foreign one (outside the
carrier's family: another object, a value kept in Python). Each such write, per property,
is cut to where its object is on the lists, as V3's scene-list model gives it (`on_lists`,
every edge taken from the read): a window that meets no span the model knows emits and
declares nothing for it (an object never on, an attachment wholly while it is off); one
that meets one steps over the two's intersection; one that covers a return (two spans) is
refused. Where the model stops before the object first comes on, a call on the handle is
refused and an `AddUpdater` item is taken where it stands. A stateless write of the
carrier's own family, a follower, is the same whenever it is made: it is emitted over the
whole window, with no read of the lists, whether its object enters late, leaves, returns
or the model stops; while the object is off it is not drawn.
A write that reads state kept in Python is stateful even where it reads no frame period
(a counter, `n += 1; m.set_x(g(n))`): it is cut to the lists together with that state.

**Two phases**, one per hook of the compile's (`Mobject._plan_updaters` and
`Mobject._emit_updaters`, each handed the scene's reached handles in update order).
`plan`, after the items' `_plan` and before the animations' clips, traces each handle's
updaters, classes each write and declares to the compile what it steps (`stepped`) and
what a live play leaves to the updater (`live`). `emit`, once the animations' clips are
written, splits each step clip around the spans the compile's freeze holds
(`suspension_spans`), checks it against the animations that write the same property
(`compiler.writers`) and writes it.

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
first parameter or a bound method's `self` (their members, their families, their handle
attributes, a verb's returned `self`) is the argument's; any other, the same object
through a closure or a global included, is a captured name's. Only an updater attached
while its object is under an animation whose copies are live is classified; one never
under such an animation is traced with its first parameter and its captured names one
object, and its writes are taken whichever way they reach it. The path rule, judged
against the live play's animated family (`suspended`: the nodes it suspends and what they
draw): through the argument, a handle in that family is the play's copy (the write is
live) and anything else is Manim's clone, whose changes the play's end drops (the write
is split around the play, and a number kept on the object or `self` is refused); through
a captured name, the object itself, frozen where the play animates it.

**Under an animation on its object** (AD7; Manim suspends an object's updaters for an
animation that plays on it, and the animation's copies may run them):

- Live copies (a top-level animation, a `Succession`'s member, a group whose every member
  holding the object introduces it, no `group=` given): what the updater writes through
  its argument of the play's animated family steps on through the play, unsplit, one step
  a frame, and its writes through the argument of anything else are split around the
  play; what it writes of the animated family through a captured name is frozen (the
  interpolation overwrites it each frame): its clip is split around the play and resumes
  from the play's end; a captured write of another object lands, one step a frame.
- Frozen copies (a member of `AnimationGroup`, `LaggedStart`, `LaggedStartMap`, which
  suspend their members' objects for the group's whole span, an introducer's object left
  out where no `group=` is given): every clip of the updater is split around the group's
  span and resumes from its end value.
- Refused, only under live copies, each ending with its one remedy: a property of one
  node written both through the argument and through a captured name in one call; a
  trace that differs between the argument as the object and as a copy (an identity test,
  a handle from the argument kept for a later frame); an animation that writes a
  property the step advances from its own old value (Manim adds the two). And under any
  animation: an updater on a morph's source across its play, or on a
  `ReplacementTransform`'s source after it; plays that hold the object's updaters where the
  compile places no hold over them (so the updater would step through them; the solve
  route places them); an updater that writes what an animation writes while nothing holds
  its own updaters (which of the two a frame shows is not decided here); a stateful write
  under a holder (frozen copies, or under live copies a captured write of what the play
  animates or an argument write its clone takes) outside a play where the release's one
  flag for the object is set at the play's start, cleared at its end and nowhere between,
  and this build holds the write over exactly that: a holder of the write plays for the
  whole of the play, and every suspender of the object there, at any depth, finishes in the
  release at the play's end (`_refuse_unplain`, `_refuse_early_finish`), the finer shapes
  waiting for the release's own spans.
- Refused with their facts and no remedy: a write around holds whose times the tree reads
  as fixed and the build's solve places elsewhere, an `.at` or `.until` having moved them,
  or that the tree does not order on a timeline that carries a pin; and, with no solve read
  (the windows route, which no build takes), any write around holds on a timeline that
  carries an `.at` or `.until` (`_hold_runs`, `_refuse_cannot_tell`).
- `call_updater=True` on an `AddUpdater` is refused: Manim's call at the attachment falls
  between two plays, which this head does not write. On the handle it is a base edit.
- A step that calls `add_updater`, `remove_updater`, `clear_updaters`, `suspend_updating`
  or `resume_updating` on any handle while it is traced (its argument, a bound `self`, a
  captured handle, a member or attribute of one of these, or a handle reached by a path the
  trace does not rebind) is refused with its facts and no remedy, as the bake's
  `BAKE_EDITS_UPDATERS` is (`_refuse_in_step`): the schedule is fixed when the scene is
  built, and Manim honours such a call from the next call. An updater that reaches a
  function whose closure reaches it again (a nested step that names itself) is refused at
  the capture, which could not finish the function's copy; at a module's top level, where
  it names itself as a global, it traces.

**Named differences** (stated where an author meets them):

- A captured read of the animated object, and a follower whose source a later animation
  of the same play moves, are read at the frame here, a frame behind in Manim; an object
  whose updater runs before the stepped one draws the stepped value at its own frame
  (AD13).
- Manim calls every updater once with a zero step on the first frame of each play, and
  once more at each later boundary between plays. A step that ignores `dt` (a counter)
  shows it: here it reads one fewer from each play's first frame, and one more fewer from
  each later boundary. Head 2 restores those calls under `frame_clock="manim"`.
- An updater's first write shows one frame after its attachment; Manim shows it on the
  attachment's frame. It is seen where the value in force differs from the function's
  first write (an absolute follower attached away from its target). Head 2 removes it
  under `frame_clock="manim"`.
- A stateless write split around a play member shorter than its play, under frozen copies
  (`AnimationGroup(Indicate(x))` beside a longer member) or under live copies as a captured
  follower of what the play animates (`x.next_to(y, UP)` written through a closure under
  `Indicate(x)`), follows again from the member's end, where Manim holds it to the play's end,
  and equals the release from there (in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`:
  `shorter_holder.out` and `shorter_holder_build.out`, case (d); `holder_ends.out` and
  `holder_ends_build.out`, case (live-follower)).
- After a `Succession` hands a frozen holder off, this build would first step the updater on
  the frame after the hand-off, where Manim steps it on the hand-off frame itself
  (`holder_ends.out` and `holder_ends_build.out`, cases (handoff) and (handoff-end), in the
  same directory). Such a holder does not play for the whole of its play, so a stateful write
  under it is refused (`_refuse_unplain`); a stateless one follows again from the frame after it.

**Named differences past a model stop**, in a stateful or foreign write only:

- Where the scene-list model stops while the object is on (a span still open at the
  stop), no exit past it is seen: the write steps to its removal or the scene's end,
  through a removal Manim would stop it at.
- An object that left before a stop and comes back after it is taken as off from its exit,
  so the write does not resume on its return (returns of a `dt` holder are 0 in V10's
  population of Manim scenes).

**Incremental**, per component of a written property: its traced step reads that
component's previous value other than by passing it through (`_growing`), whatever
methods made it; `move_to` sets a position outright, `shift` and `set_x(get_x() + dt)`
advance it.

**Limits.** A stateful write under a holder builds only in a play whose release flag for
the object runs from the play's start to its end with no finish between, and that a holder
of the write spans: a holder that starts late in its play with none spanning it (the flag
set late), a `Succession`'s member suspending the object (its finish resumes the updaters
before the play ends), a pin in the play, and a time the solve places elsewhere than the
tree all refuse, though some of them the release would draw as this build does. The refusal
of an animation beside a step that advances from its own old
value counts a rotation or a scale about the object's own centre as a step of translation,
though Manim's sum is then exact. A read the tracer does not rebind (a path through a library's own objects)
is taken as a constant, its value at the compile, and a change the updater makes to a
library object's attributes (other than a container's or a `SimpleNamespace`'s) is not
seen: it is made once, at the compile, on the author's object. A random draw is no such
read: one the trace reaches (a module function of `random` or `numpy.random`, a method of
a `Generator`, `RandomState`, `BitGenerator` or `random.Random`, seeded or not, called by
the updater or inside a library it calls) is refused at its line, since its value would be
held for every frame (`_refusing_draws`); the values drawn before the timeline into a
`SampledTable`, read at the seconds the updater counts, step as Manim's draws do. A
generator made and seeded inside the call is refused too, though Manim then draws the same
value each frame. Not seen: a draw outside those generators (`os.urandom`, `uuid.uuid4()`)
and one made from C or Cython code, which calls no Python method; nor a generator's
method stored on an object and called later through an attribute by palladion's own code,
at a site that once called a safe function there.
An iterator the updater holds is no such read either: a value a step takes from it would
be taken once, at the compile, and held for every frame, where Manim's call takes the next
one each frame. So wherever the capture meets one, the updater is refused by name at the
capture, whether or not a step would advance it (`_unsteppable`: a generator, an iterator of
the standard library's, known by its module's name (`sys.stdlib_module_names`), whether
built in, a shared library or pure Python (`iter(...)`, `itertools.cycle`, `csv.reader`,
`csv.DictReader`, `os.scandir`, `struct.iter_unpack`), an io object that can be read (a
closed one, or one whose `readable()` raises, counts), an object of a class of the author's
that has `__next__`, however it got it (defined, inherited or assigned; a class is a
third-party library's or palladion's where its module has a file that is palladion's own,
in site-packages or under Python's prefix, and the author's otherwise, so a class whose
module has no file counts as the author's: a notebook's cell, exec'd source), a handle
among them, and a builtin method bound to any of these, such as
`f.readline` or `it.__next__`; a write-only file or `stderr`, written to, consumes nothing
and traces). The capture meets what it rebinds: a closure's cells, the globals the code
names, the defaults, a bound `self`, the attributes of an author's object or a
`SimpleNamespace`, the handle behind every view the trace makes, reuses or is handed (a
`mob.live` view among them), the attributes of a handle (underscore and double-underscore
ones included; Python's special names, such as `__dict__`, and the view's own are not the
author's), and the items of a list, a tuple and a dict's values among these. Before the
check, the code may read the value's type, or an attribute of a function that holds it;
nothing iterates or calls the value, and the check itself calls nothing on it but an io
object's `readable()`. The values put before the timeline into a `SampledTable`, read at
the seconds the updater counts, step as Manim's calls do. Not seen, so that a value taken
there is held for every frame and the author's iterator moves:
- an iterator of a third-party library's class: numpy's (`array.flat`, `np.nditer`) pass
  through as constants, as before;
- an iterator held as a dict's key, or inside an object array, a library's object, or an
  author's object or a `SimpleNamespace` kept on a handle's attribute, which no walk checks;
- an iterator held as a set's member, or inside a named tuple or a frozenset: the capture's
  walk of a closure's or a stand-in's values does not enter these, and the walk of a
  handle's attributes before its view is made enters them but checks only the containers
  it would iterate, passing over a plain iterator among their members;
- an iterator a property of an author's object advances when read: `_Stand.__getattr__`
  runs the property on the author's object itself, during the trace, so the property has
  advanced it before any check runs;
- an object that lies about its class (a custom `__class__`) can be misclassified by the
  check's `isinstance(v, io.IOBase)`, which comes before the test of its `__next__`.
A container on a handle's attribute that is its own iterator (its class defines `__next__`
and its `__iter__` returns it) is refused before the handle's view is made, as an iterator
the capture meets: the view's making iterates the containers on a handle's attributes
(`.animate`'s `_Views._rebound`), which would advance it. A plain iterator there the view's
making only meets.
The refusals of reads of what another node draws (below) are plain, comparing no value,
until the `Transform` cut makes the pair readable. After a `ReplacementTransform`, a read
of the target that a refusal's remedy names follows a later move of the target, where
Manim's source stays where the target was at the play's end. A foreign write that is
absolute at every frame, reading the frame period and not its own previous value, shows
the source's held value during the play, as a stateless follower does. A stateful step
that reads an object a follower of a morph's source writes is not refused: during that
play it folds in the follower's value, which follows the source's held value and not the
drawn pair, until the `Transform` cut makes the pair readable.
A child pinned inside a `Parallel` (`Parallel(AnimationGroup(rt), Wait(1).at(2))`, which
plays to 3 s) holds the group past what `length` gives it (1 s), and the clock ends the
group there, so an updater removed right after the group escapes the check after the play.
The refusal of holds this build places no hold over lists every hold that no returned span
names, so it also refuses where a live play's drop already covers them (a write through the
argument to another object, dropped over a longer `Indicate` beside the holds): it refuses in
the safe direction until the solve route places such holds and lifts the refusal.

**Reads of what another node draws.** An updater's read of a handle is a read of that
handle's own node, and some animations draw a handle through another node, which the read
does not see (the plays declare it, `drawn_elsewhere()`). A stateful write (`_stateful`)
carries what it read past the play, so it is refused there, each refusal ending with its
one remedy (`_check_drawn`); a stateless follower is right again once the play ends, and
stays a named difference:

- A morph's source (`ReplacementTransform`, `ClockwiseTransform`,
  `CounterclockwiseTransform`, the matched parts of `TransformMatchingShapes`) reads its
  own place and style through the play, where Manim's moves and restyles in place towards
  the target's.
- After a `ReplacementTransform` (or a subclass's) Manim's source, off the scene, keeps the
  target's place and style, and here it keeps its own: a read of it there is refused,
  stateful or not, and the remedy reads the target instead.
- `TransformFromCopy`'s target reads its own place and style from the play's first frame,
  where Manim's starts at the source's and morphs to its own.
- A read of paint opacity (`get_fill_opacity()`, `get_stroke_opacity()`) does not follow a
  fade of its node or an ancestor (`FadeIn`, `FadeOut`, the `FadeTransform` family, a
  morph's pair, the unmatched parts of `TransformMatchingShapes`): the fade writes the
  node's opacity, which those reads do not include, so it is refused unless that opacity
  is held at 0 through the fade. A read of place or size (`get_center()`, `get_width()`)
  follows a fade's shift, a grow and a `Create`.

A member of the drawn handle without points (an empty `VGroup()`) leaves no read when
read, where Manim's morph fills it with moving parts (`grown_member.out` and
`grown_member_copy.out` in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`): an updater
that reaches one, by its argument or by what it captures, is refused as a read of it. A
member the pair share is refused during the play as any member of the source is, in
whatever slot. After the play a read of it, the target's remedy among them, is not refused:
it reads where the member is drawn here, where Manim's, shared in another slot, stays at the
place of the member the release pairs it with (`VGroup(c, a)` into `VGroup(b, c)`: `c` moves
from x = 0 to `b`'s x = 2 and stays there, `shared_swapped.out` in the same directory).

**Seams.** What V3's compile does not give yet is asked through one function each,
raising its own `WaitsForV3` subclass (`WAITING`): which items suspend a node and over
what span, for classing them (`suspenders`); the spans over which Manim's suspension
holds an object, clustered as the freeze clusters, which a step clip is split around
(`suspension_spans`); the nodes a suspending item animates (`suspended`, which this base
already answers); where an object is on Manim's scene lists (`on_lists`, V3's read of its
scene-list model, whose result types `Edge`, `Span`, `OnLists` and `STOPPED` are this
module's until V3's land); the live rule that drops an animation's own change of a property an
updater writes through its argument (`live`). An animation beside an updater on another
object that writes what the updater writes waits for the compile too (`beside`). The
compile's leaving a stepped property to its clip under a suspension is V3's
`Compiler.stepped`, needed by no build here: a step of a property whose authored value
follows an expression is refused. The compile's two hooks are V3's too: until they land, nothing calls `plan`
and `emit`.
"""

from __future__ import annotations

import contextlib
import copy
import dis
import functools
import inspect
import io
import itertools
import random
import sys
import threading
import types
import weakref
from collections.abc import MutableMapping, MutableSequence, MutableSet
from dataclasses import dataclass, field
from typing import NamedTuple
from fractions import Fraction

import numpy as np

from palladion.expr import Expr, call_site

from ._base import ManimAnimation

# -- what V3 has not built: one seam each ------------------------------------------------


class WaitsForV3(NotImplementedError):
    """A seam's answer needs a read of V3's compile that is not built yet. Each seam raises
    its own subclass (`WAITING`), so a test can name the one it waits for."""

    seam = ""


WAITING = {name: type(f"WaitsForV3_{name}", (WaitsForV3,), {"seam": name})
           for name in ("suspenders", "suspension_spans", "suspended", "live", "beside", "on_lists")}


class UpdaterRefused(ValueError):
    """An updater the emitter refuses: the message states the facts and ends with the one
    thing to do."""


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


def suspension_spans(compiler, node, prop=None) -> list:
    """`(items, interval)` for each span over which Manim's suspension holds `node`'s
    updaters, clustered as the compile's freeze clusters (`items` a tuple of the items it
    stands for): V3's `Compiler.suspension_spans(node, prop=None)`, every suspending leaf
    of a frame or more that holds the node, those writing `prop` included, less those
    declared `live` for `node.prop`. A step clip of `node.prop` is split around them.
    Asked in the emit phase only, and only of a write that some suspension splits (this
    module's docstring); answered here only where nothing names the node."""
    read = getattr(compiler, "suspension_spans", None)
    if read is not None:
        return list(read(node, prop))
    if not _named_by_any(compiler, node):
        return []
    raise WAITING["suspension_spans"](f"the spans over which Manim's suspension holds {_node_name(node)}, which "
                                      f"its step clip of {prop} is split around, wait for V3's "
                                      "Compiler.suspension_spans (AD7)")


def suspended(compiler, item) -> list:
    """Every node `item` suspends and what those draw: V3's `Compiler.suspended(item)`, for
    a group the whole group's family less every `Succession`'s members. Asked only of an
    item `suspenders` or `suspension_spans` gave (a lagged group, never its member): the
    animated family against which a write under a live play is told live or frozen."""
    read = getattr(compiler, "suspended", None)
    if read is not None:
        return list(read(item))
    raise WAITING["suspended"](f"which nodes {_play(item)} at {_where(item.site)} suspends waits for V3's "
                               "Compiler.suspended (AD7)")


# The scene-list model's read: V3's types (`palladion.timeline.listpresence`, c3/v3-suspenders),
# taken from there where they exist, and stood in for here, in this one place, until they do.
try:
    from palladion.timeline.listpresence import STOPPED, Edge, ModelStops, OnLists, Span
except ImportError:  # V3's head not here yet
    class ModelStops(Exception):
        """Where the scene-list model stops (`OnLists.stop`): `fact` the stop as a clause, no
        remedy and no final period, for a refusal to quote."""

        def __init__(self, fact: str, reason: str):
            super().__init__(reason)
            self.fact = fact

    class Edge(NamedTuple):
        """An instant the model names: `at` ("begin", "setup" for a `Succession` member's
        set-up mid-play, "end") of the timeline item `item`, inside the root child `child`; the
        root item's "begin" is the scene's start, for what is listed before the timeline."""

        child: object
        item: object
        at: str

    class _Stopped:
        def __repr__(self) -> str:
            return "STOPPED"

    STOPPED = _Stopped()  # a span's end the model never reached: it stopped while the span was open

    class Span(NamedTuple):
        """One stretch over which Manim's lists hold the handle: `on` to `off`, each an `Edge`;
        `off` None to the scene's end, `STOPPED` where the model stopped while it was open."""

        on: Edge
        off: object

    class OnLists(NamedTuple):
        """V3's `Compiler.on_lists(handle)`: every `Span` up to the model's stop, in time order,
        and `stop`, the `ModelStops` where it stopped (None where it played the whole timeline)."""

        spans: tuple
        stop: object


def on_lists(compiler, handle) -> OnLists:
    """Where `handle` is on Manim's scene lists, from V3's scene-list model (`OnLists`):
    `Compiler.on_lists(handle)`, callable from `_plan` on, never raising. Manim calls no
    updater of an object off its lists."""
    read = getattr(compiler, "on_lists", None)
    if read is not None:
        return read(handle)
    raise WAITING["on_lists"](f"where {handle!r} is on Manim's scene lists waits for V3's Compiler.on_lists, a "
                              "read of its scene-list model")


def _declare_stepped(compiler, node, prop) -> None:
    """Tells the compile that `node`'s `prop` is stepped, so that its freeze leaves it to the
    step clip (V3's `Compiler.stepped`, asked before the freeze plans). Without that read
    nothing is lost here: a followed property, the one the freeze would hold, is refused
    before it is stepped (`_refuse_followed`)."""
    read = getattr(compiler, "stepped", None)
    if read is not None:
        read(node, prop)


def _refuse_followed(w: Write, upd: str, site) -> None:
    """A step clip on a property whose authored value follows an expression: the clip
    carries the value from frame to frame, from the one in force at its start."""
    v = w.node.stored(w.prop)
    expr = next(c for c in (v if isinstance(v, (tuple, list)) else (v,)) if isinstance(c, Expr))
    h = w.handle if w.handle is not None else _node_name(w.node)
    raise UpdaterRefused(
        f"{upd} steps {h!r}'s {w.prop}, whose authored value follows an expression ({expr._shown()}): a step clip "
        "carries the value from frame to frame, so the expression would be read once, at the clip's start, and "
        f"dropped after it. Set {h!r}'s {w.prop} to a value, not an expression, before {upd} is attached at "
        f"{_where(site)}.")


def _declare_live(compiler, item, node, prop) -> None:
    """V3's `Compiler.live(node, prop, item)`, asked in the plan phase. With `prop`: the
    updater sets `node`'s `prop` outright through its argument while live copies of `item`
    play, so the play's own change there does not show; declared for an absolute write
    only (Manim adds an increment to the play's change, which is refused,
    `_check_writers`), and without the read the clash shows only once the animations'
    clips are written (`_live_rule`). With `prop` None: `node` carries updaters that run
    through `item`'s live copies, so its suspension spans for the carrier
    (`suspension_spans(node, None)`) leave `item` out."""
    read = getattr(compiler, "live", None)
    if read is not None:
        read(node, prop, item)


def _live_rule(compiler, item, node, prop, updater) -> None:
    """The live rule (AD7): under live copies, an animation's own change of a property an
    updater writes through its argument does not show (Manim's copies follow the updater),
    so the compile writes no clip of the animation's there. V3's, not built: the compile
    writes the animation's clip, which would overlap the step clip."""
    raise WAITING["live"](f"{_play(item)} writes {_node_name(node)}'s {prop}, which {updater} sets each "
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


def _node_name(node) -> str:
    return f"{node.type_name}[{node.key!r}]" if getattr(node, "key", None) else node.type_name


# -- the attach surface: Manim's names on the handle --------------------------------------
# The record is the handle's own (`__dict__[_LOG]`), a list of `(event, the handle a method
# is bound to or None)` in call order, so `copy()` carries it as Manim's copy carries
# `updaters`: the copy's captured names still name what they named, and a method bound to
# the handle itself is bound to the copy (the copy maps the handle in the pair to itself,
# as Manim's deep copy rebinds `__self__`).

_LOG = "_updaters"


@dataclass(frozen=True, eq=False)
class _Event:
    kind: str  # "add" | "remove" | "clear" | "suspend" | "resume"
    fn: object = None
    index: int | None = None
    site: tuple = ("<unknown>", 0)
    item: bool = False  # a timeline item's (`AddUpdater`, ...), not a call on the handle


def _record(handle, event: _Event) -> None:
    own = event.fn.__self__ if isinstance(event.fn, types.MethodType) and event.fn.__self__ is handle else None
    handle.__dict__.setdefault(_LOG, []).append((event, own))


def _events(handle) -> list:
    """The handle's record as events, a method bound to the handle bound to this one."""
    out = []
    for e, own in handle.__dict__.get(_LOG, ()):
        if own is not None and e.fn.__self__ is not own:
            e = _Event(e.kind, types.MethodType(e.fn.__func__, own), e.index, e.site)
        out.append(e)
    return out


def _takes_dt(fn) -> bool:
    """Manim's test (`Mobject.update`): the step goes to a parameter named `dt`."""
    try:
        return "dt" in inspect.signature(fn).parameters
    except (TypeError, ValueError):
        return False


def _call_now(handle, fn) -> None:
    """Manim's call of an updater at the line (`call_updater`, `resume_updating`): run on
    the handle itself, a base edit, with a zero step, made before time runs. Every read
    it makes is the value authored at that line (`Node.base`), as Manim's call reads it,
    so what it writes is a constant wherever those are (a base that already follows an
    expression stays that expression)."""
    from palladion.core.nodes import Node

    real = Node.read

    def authored(node, prop, component=0, *, captured=False):
        b = node.base(prop)
        if type(b).__name__ == "FromCurrent":  # no authored value: the engine's
            return real(node, prop, component, captured=captured)
        return b if node._prop(prop).components == 1 else b[component]

    Node.read = authored
    try:
        if _takes_dt(fn):
            fn(handle, 0)
        else:
            fn(handle)
    finally:
        Node.read = real


def _checked(fn, index, what: str):
    if not callable(fn):
        raise TypeError(f"{what} takes a function of the mobject (and of dt), not {type(fn).__name__}")
    if index is not None and (isinstance(index, bool) or not isinstance(index, (int, np.integer))):
        raise TypeError(f"{what}(index=...) is a list index or None, not {index!r}")
    return None if index is None else int(index)


# `.traces`: the `_Capture` of each trace running on this thread, innermost last: the traces whose
# `_run` is on this thread's call stack now, whatever context the code it calls runs in (`_run`)
_STEPPING = threading.local()


def _refuse_in_step(handle, method: str) -> None:
    """A schedule verb reached while a step is traced: on a view of a trace (the argument,
    a bound `self`, a captured handle, a member or attribute reached from any of these), or
    on any handle while a trace runs (one the call reaches by a path the trace does not
    rebind). Its facts are the bake's `BAKE_EDITS_UPDATERS`, with no remedy."""
    try:
        d = object.__getattribute__(handle, "__dict__")
    except AttributeError:
        d = {}
    fam = d.get("_vs")
    view = _Family is not None and isinstance(fam, _Family)
    stepping = getattr(_STEPPING, "traces", ())
    if not view and not stepping:
        return
    fn = stepping[-1].current if stepping else fam.current  # the step running, else the view's last
    raise UpdaterRefused(
        f"{_updater_name(fn) if fn is not None else 'An updater'} at {_where(call_site())} calls {method} on "
        f"{d.get('_real', handle)!r} while it steps; the updaters' schedule is fixed when the scene is built, and "
        "Manim honours such a call from the next call.")


def add_updater(handle, update_function, index=None, call_updater=False):
    """Manim's `Mobject.add_updater` on the handle: an edit of the object before time runs,
    wherever the script writes it, so `update_function(m)` or `update_function(m, dt)` runs
    on `handle` every frame from the scene's start until a removal, as step clips (this
    module's docstring; during the scene, `AddUpdater`). `index` places it among the
    handle's updaters (Manim's list order, the order they run in); `call_updater` runs it
    once now, with a zero step, as a base edit. Returns `handle`."""
    _refuse_in_step(handle, "add_updater")
    index = _checked(update_function, index, "add_updater")
    _record(handle, _Event("add", update_function, index, call_site()))
    if call_updater:
        _call_now(handle, update_function)
    return handle


def remove_updater(handle, update_function):
    """Manim's `Mobject.remove_updater` on the handle: undoes the attachments of
    `update_function` made on the handle before it in the script (one made during the
    scene, `AddUpdater`, is ended by `RemoveUpdater`). Returns `handle`."""
    _refuse_in_step(handle, "remove_updater")
    _record(handle, _Event("remove", update_function, None, call_site()))
    return handle


def clear_updaters(handle, recursive=True):
    """Manim's `Mobject.clear_updaters` on the handle: every updater attached on `handle`
    before it in the script, and with `recursive` on its members (as they stand now), is
    taken off. Returns `handle`."""
    _refuse_in_step(handle, "clear_updaters")
    site = call_site()
    for h in _family(handle, recursive):
        _record(h, _Event("clear", None, None, site))
    return handle


def suspend_updating(handle, recursive=True):
    """Manim's `Mobject.suspend_updating` on the handle: `handle`'s updaters (with
    `recursive`, its members' too) do not run from the scene's start, unless a
    `resume_updating` follows it in the script. Returns `handle`."""
    _refuse_in_step(handle, "suspend_updating")
    site = call_site()
    for h in _family(handle, recursive):
        _record(h, _Event("suspend", None, None, site))
    return handle


def resume_updating(handle, recursive=True):
    """Manim's `Mobject.resume_updating` on the handle: `handle`'s updaters (with
    `recursive`, its members' too) run again, and Manim's `update(dt=0)` runs them once
    now, as a base edit. Returns `handle`."""
    _refuse_in_step(handle, "resume_updating")
    site = call_site()
    family = _family(handle, recursive)
    for h in family:
        _record(h, _Event("resume", None, None, site))
    for h in family:
        for fn in _attached_now(h):
            _call_now(h, fn)
    return handle


def _family(handle, recursive: bool) -> list:
    return list(handle.get_family()) if recursive else [handle]


def _attached_now(handle) -> list:
    """The updaters the handle's calls leave attached and running at the scene's start, in
    order (Manim's `updaters` before the first play), or none while suspended there."""
    fns, suspended = [], False
    for e in _events(handle):
        if e.kind == "add":
            if e.index is None:
                fns.append(e.fn)
            else:
                fns.insert(e.index, e.fn)
        elif e.kind == "remove":
            fns = [f for f in fns if not f == e.fn]  # Manim's `remove_updater` matches by `==`
        elif e.kind == "clear":
            fns = []
        else:
            suspended = e.kind == "suspend"
    return [] if suspended else fns


# -- the timeline's items: attachment and removal during the scene -----------------------

# C3's names for the items: Manim's method in capitals, the handle first, then Manim's own
# arguments with its defaults. Every message and export reads them here, so a rename is
# one edit. The later head's two are named, not built.
ITEMS = {"add": "AddUpdater", "remove": "RemoveUpdater", "clear": "ClearUpdaters"}
LATER_ITEMS = {"suspend": "SuspendUpdating", "resume": "ResumeUpdating"}


def _code_name(fn) -> str:
    """The updater as the author's code names it, where it has a name."""
    name = getattr(fn, "__name__", None)
    return name if isinstance(name, str) and name.isidentifier() else _updater_name(fn)


class _UpdaterItem(ManimAnimation):
    """An attachment or removal during the scene (`ITEMS`): a leaf of length 0 that writes
    no clip, puts nothing on or off the screen and suspends nothing, standing between two
    children of the scene's root `Sequential`. The emitter reads it (`_timed`)."""

    kind = ""

    def __init__(self, mobject, update_function=None, index=None, recursive=True):
        super().__init__(mobject, run_time=0.0, suspend_mobject_updating=False)
        self.update_function, self.index, self.recursive = update_function, index, recursive

    def changes(self) -> list:
        return []

    def removes(self):
        return ()

    def _text(self) -> str:
        """The item as the author writes it."""
        args = [repr(self.mobject)] + ([_code_name(self.update_function)] if self.update_function is not None else [])
        return f"{type(self).__name__}({', '.join(args)})"


class _AddUpdater(_UpdaterItem):
    """Manim's `add_updater` during the scene: `update_function` runs on `mobject` every
    frame from the next child of positive length of the scene's root `Sequential` until a
    removal (`RemoveUpdater`, `ClearUpdaters`) or the scene's end. Manim's call at the
    attachment (`call_updater=True`) falls between two plays, which this head does not
    write: refused."""

    kind = "add"
    _no_play = True  # V3's scene-list model plays no updater item: it changes no list

    def __init__(self, mobject, update_function, index=None, call_updater=False):
        index = _checked(update_function, index, ITEMS["add"])
        super().__init__(mobject, update_function, index=index)
        if call_updater:
            raise UpdaterRefused(
                f"{self._text()[:-1]}, call_updater=True) at {_where(self.site)}: Manim calls "
                f"{_updater_name(update_function)} once when it is attached, which this build does not write "
                f"between two plays yet. Write {self._text()} without call_updater=True.")


class _RemoveUpdater(_UpdaterItem):
    """Manim's `remove_updater` during the scene: every attachment of `update_function` to
    `mobject` ends at the end of the previous child of positive length of the scene's
    root `Sequential`."""

    kind = "remove"
    _no_play = True  # V3's scene-list model plays no updater item: it changes no list

    def __init__(self, mobject, update_function):
        _checked(update_function, None, ITEMS["remove"])
        super().__init__(mobject, update_function)


class _ClearUpdaters(_UpdaterItem):
    """Manim's `clear_updaters` during the scene: every updater of `mobject`, and with
    `recursive` of its members' (as they stand at the compile), ends at the end of the
    previous child of positive length of the scene's root `Sequential`."""

    kind = "clear"
    _no_play = True  # V3's scene-list model plays no updater item: it changes no list

    def __init__(self, mobject, recursive=True):
        super().__init__(mobject, recursive=bool(recursive))


for _cls in (_AddUpdater, _RemoveUpdater, _ClearUpdaters):
    _cls.__name__ = _cls.__qualname__ = ITEMS[_cls.kind]
    globals()[_cls.__name__] = _cls
del _cls


# -- the tracer ---------------------------------------------------------------------------

_PKG = __file__.rsplit("/animation/", 1)[0] + "/"  # palladion's own files, its tests excepted


def _internal(file: str) -> bool:
    return file.startswith(_PKG) and "/tests/" not in file[len(_PKG):]


def _author(fn) -> bool:
    """A function of the author's (traced through: its captured names are rebound), not of
    Python, numpy or palladion."""
    code = getattr(fn, "__code__", None)
    return code is not None and _author_file(code.co_filename)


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
        from palladion.mobject.animate import VIEW_BOOKKEEPING


        def __getattribute__(self, name):
            val = object.__getattribute__(self, name)
            if name[:1] == "_" and (name in VIEW_BOOKKEEPING or len(name) > 4 and name[:2] == name[-2:] == "__"):
                return val  # the view's own, and Python's special names (`__xs` is the author's: checked)
            f = sys._getframe(1)
            if not _internal(f.f_code.co_filename):
                fam = object.__getattribute__(self, "__dict__").get("_vs")
                if isinstance(fam, _Family) and fam.capture is not None:  # before anything probes it
                    fam.capture.attribute(self, name, val, (f.f_code.co_filename, f.f_lineno))
                if name[:1] != "_":
                    if isinstance(fam, _Family) and callable(val):
                        fam.log.append((self, name, (f.f_code.co_filename, f.f_lineno), fam.current))
                    elif isinstance(fam, _Family) and fam.capture is not None and _held(val):
                        return fam.capture.view_held(self, name, val, fam)
            return val

        def __setattr__(self, name, value):
            f = sys._getframe(1)
            fam = object.__getattribute__(self, "__dict__").get("_vs")
            if not _internal(f.f_code.co_filename) and isinstance(fam, _Family) and fam.capture is not None:
                fam.capture.view_attribute(self, name, fam)
            super(got, self).__setattr__(name, value)

        got = _LOGGED[cls] = type(cls.__name__, (cls,), {"__getattribute__": __getattribute__,
                                                         "__setattr__": __setattr__, "__module__": cls.__module__})
    return got


def _family_views():
    from palladion.mobject.animate import _Views

    class Family(_Views):
        """One family of views of one trace: the argument's, or the captured names'."""

        def __init__(self):
            super().__init__(captured=False, builder=_Chain())
            self.log: list = []  # (view, method, (file, line), the updater) the author's code reached
            self.current = None  # the updater running
            self.capture = None  # the trace's `_Capture`, where an attribute the author sets is state
            self.forks = False  # a play copies the object: what is kept on these views is the play's clone's

        def _held_handle(self, h) -> None:
            """The real handle behind `h` (itself, or the handle a view of any family is
            of), checked: a view inherits its class's `__next__`."""
            if self.capture is not None:
                real = _real_of(h)
                if _unsteppable(real) is not None:
                    self.capture.check(real, repr(real))

        def viewed(self, arg):
            # every view it gives, made, reused or handed in (`mob.live`), meets the check once
            from palladion.mobject.handle import Mobject

            if isinstance(arg, Mobject):
                self._held_handle(arg)
            return super().viewed(arg)

        def _make(self, real):
            if self.capture is not None:  # on every path to a view: the handle itself, the containers
                self._held_handle(real)  # the view's making iterates
                self.capture.before_view(real)
            v = super()._make(real)
            if self.capture is not None:  # a number kept on the handle, as the trace runs again on its read
                for place, got in self.capture.inject.items():
                    if place[0] == "hattr" and place[1] == id(real):
                        v.__dict__[place[2]] = got
            v.__class__ = _logged_class(type(v))
            return v

    return Family


_Family = None  # made on first use (`mobject.animate` imports the timeline)


def _new_family():
    global _Family
    if _Family is None:
        _Family = _family_views()
    return _Family()


@dataclass
class Write:
    """One property of one node an updater writes: its step from the previous frame."""

    node: object
    prop: str
    handle: object  # the handle whose view wrote it
    change: object  # timeline.animation.Change, taken at progress 1
    path: str | None  # "argument" | "captured"; None where the trace did not tell them apart
    incremental: bool  # some component advanced from its own old value (`growing`)
    lines: list = field(default_factory=list)  # (file, line) of the calls that wrote it
    fn: object = None  # the step itself, where no view's change gives it (a value kept in Python)
    growing: tuple = ()  # per component: whether its step reads its own previous value (`_growing`)
    origin: object = None  # the updater whose write it is, among those traced together
    reads_state: bool = False  # its step reads a value kept in Python (`trace`): stateful (`_shown`)
    reached: frozenset = frozenset()  # id of each handle the call reaches by argument or capture (`_reached`)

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
    both: list  # (node, prop, argument's lines, captured lines, the updater): one property written both ways
    log: list  # (path, method, (file, line), the updater) of every call the author's code made on a view


def trace(fns, handle, *, dt: float, split: bool = False, state=None) -> Trace:
    """Runs `fns` (a handle's updaters, in order) once on views of `handle` and of what
    they capture, with `dt` the frame period, and gives each property of each node they
    write as a `Write`. With `split`, the first parameter's views and the captured names'
    are apart, as Manim's copies are from the object (`m is d` is False), and each write
    is told by its path; without, they are one object, as outside a play.

    State the call keeps in Python, a number in a closure, a global, a container's item (a
    library's `dict`, `list` or `set` subclass whose copy keeps its type included, and a
    container on a handle's attribute, read as its copy), an attribute of an author's
    object, a `SimpleNamespace` or a handle (`m.t`, `self.t`) that it advances, is state outside the mobject (AD13's case 2): `state(place, label,
    value)` gives the expression that stands for it at the previous frame (a read of a
    value the emitter steps), and the trace is run again on those reads; the number the
    call leaves there is that value's step (a `Write` on the node `state` read). The
    author's objects are left as they were. Refused here: a number kept on the object or
    on a bound `self` while a play copies the object (`split`: Manim's copy clones it and
    drops the clone's changes at the play's end); other state kept in Python (a list
    grown, an array changed in place wherever it is kept, each component then a tracker of
    its own), or any where `state` is None; an edit of a handle the call
    reaches by a path the trace does not rebind."""
    fns = list(fns) if isinstance(fns, (list, tuple)) else [fns]
    first = _run(fns, handle, dt, split, {})
    kept = first[2].kept()
    if not kept:
        return _reached(_traced(*first), first)
    numbers = [k for k in kept if k[0][0] in _VALUED and _scalar(k[2]) and _scalar(k[3])]
    other = next((k for k in kept if k not in numbers), None)
    if other is not None or state is None:
        _refuse_state(other or kept[0], kept)
    forked = [k for k in kept if k[0] in first[2].forked]
    if forked:
        place, label, _, _, fn = forked[0]
        owner = first[2].owners.get(place, handle)
        raise UpdaterRefused(
            f"{_updater_name(fn)} advances {label}, a number it keeps on {owner!r}, while a play copies {handle!r}: "
            "Manim clones the number for the play and drops the clone's changes at its end. "
            f"Keep {label} in a ValueTracker the updater reads through a closure.")
    inject = {place: state(place, label, v) for place, label, v, _, _ in numbers}
    again = _run(fns, handle, dt, split, inject)
    out = _traced(*again)
    kept_nodes = {id(v[1]) for v in inject.values()}
    for w in out.writes.values():
        w.reads_state = _reads_any(w, kept_nodes)
    for place, label, now, fn in again[2].states(inject):
        node = inject[place][1]
        out.writes[(id(node), "value")] = Write(node, "value", None, None, "captured", True, [],
                                                fn=_state_step(now, node), growing=(True,), origin=fn)
    return _reached(out, again)


def _reached(t: Trace, run) -> Trace:
    """`t` with each write's `reached`: the handles of the run's views, the argument's family
    and each handle its updaters capture, with theirs. A read of a handle without points
    leaves no `Read` (a view's box of nothing is the origin), so what was reached is what
    `_check_drawn` refuses a pointless member by."""
    reached = frozenset(id(v.__dict__["_real"]) for fam in run[:2] for v in fam.views.values())
    for w in t.writes.values():
        w.reached = reached
    return t


def _reads_any(w: Write, nodes: set) -> bool:
    """Whether `w`'s traced step reads a node of `nodes` (by id)."""
    return any(id(n) in nodes for n, _, _ in _reads(w))


def _reads(w: Write) -> list:
    """`(node, channel, property)` of each Read leaf of `w`'s traced step (the core's
    `ReadTarget`; the property's name on the property channel, else None)."""
    from palladion.core.nodes import Components, Prop, StepState
    from palladion.expr import param
    from palladion.ir.schema_fb import ExprOp as Op

    n = len(w.node._prop(w.prop).neutral)
    out = w.step(StepState(Components(tuple(param(1 + j) for j in range(n))), param(n + 2), param(n + 1), param(0)))
    seen, found = set(), {}
    stack = [e for e in out if isinstance(e, Expr)]
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        t = e.owner
        if e.op == Op.Read and getattr(t, "node", None) is not None:
            # The property's name as the core's own lookup gives it (`_prop_names().get(pid)`): the
            # attribute a `Prop` with that pid is bound to, the node's own class first up its MRO and
            # each class's last binding first, so a subclass's wins as there and an alias does not
            # rename it (`Prop.name` is shared); None for an id no class defines.
            prop = next((name for k in type(t.node).__mro__ for name, v in reversed(vars(k).items())
                         if isinstance(v, Prop) and v.pid == t.property), None) if t.channel == "property" else None
            found.setdefault((id(t.node), t.channel, prop), (t.node, t.channel, prop))
        stack.extend(x for x in e.args if isinstance(x, Expr))
    return list(found.values())


_VALUED = ("cell", "global", "item", "attr", "hattr")  # places that hold one value (not a size, keys, an array)


def _refuse_state(k, kept) -> None:
    """State kept in Python that is not a number the emitter steps: an array changed (a
    tracker per component), a container grown, an object replaced."""
    place, name, original, now, fn = k
    array = place[0] == "array" or isinstance(original, np.ndarray) or isinstance(now, np.ndarray)
    keep = (f"Keep each component of {name} on its own ValueTracker" if array else f"Keep {name} on a ValueTracker")
    raise UpdaterRefused(
        f"{_updater_name(fn)} keeps state in Python between frames ({', '.join(dict.fromkeys(x[1] for x in kept))}), "
        "which a step clip carries only where it is a number: each frame's step is traced once, at the compile. "
        f"{keep}, read with get_value() and advanced with increment_value().")


def _scalar(v) -> bool:
    return isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, bool)


def _state_step(now, node):
    from palladion.expr import lift

    second = node._prop("value").components

    def step(s):
        return (lift(now),) + tuple(s.value[1:second])

    return step


def _run(fns, handle, dt, split, inject) -> tuple:
    if not hasattr(sys, "monitoring"):  # before the capture: its refusals name a line by 3.11's positions
        v = sys.version_info
        raise RuntimeError("tracing an updater needs Python 3.12 or later (sys.monitoring); "
                           f"this is {v.major}.{v.minor}")
    arg_family = _new_family()
    cap_family = _new_family() if split else arg_family
    cap_family.log = arg_family.log  # one log, in call order (`_parted` compares the order)
    capture = _Capture(cap_family, {k: v[0] for k, v in inject.items()})
    arg_family.capture = cap_family.capture = capture
    arg_family.forks = split
    capture.current = fns[0]  # the handle's attributes are each updater's: the first holds them first
    arg = arg_family.view(handle)
    outer = getattr(_STEPPING, "traces", ())
    _STEPPING.traces = (*outer, capture)
    try:
        for fn in fns:
            arg_family.current = cap_family.current = capture.current = fn
            before = _snapshot(handle)
            g = _bound(fn, capture, arg_family, split)
            with _refusing_draws(fn):
                if _takes_dt(fn):
                    g(arg, dt)
                else:
                    g(arg)
            _refuse_reached(handle, before, fn)
            if len(fns) > 1:
                _credit(arg_family, cap_family, fn, capture.credits)
    except Exception as e:
        _as_written(e, fns, (arg_family, cap_family))
        raise
    finally:
        _STEPPING.traces = outer
    return arg_family, cap_family, capture, split


# A draw from a generator, reached while the trace runs the updater: the trace runs it once,
# at the compile, so the value drawn would be held for every frame. Python's calls are
# watched for the trace's span (`sys.monitoring`'s CALL event): every draw ends in a call of
# a generator's method, made in Python code, at the author's line or inside a library the
# author called, and the event comes before the call runs, so the author's generator is
# left as it was.
_GENERATORS = (random.Random, np.random.Generator, np.random.RandomState, np.random.BitGenerator)
_NOT_DRAWS = frozenset({"getstate", "setstate", "seed", "get_state", "set_state", "spawn", "jumped", "advance"})
_BOUND = (types.BuiltinMethodType, types.MethodType)
_WATCHING: list = []  # the tool id while a trace watches (a trace inside a trace watches once)
# palladion's own modules the trace runs through that call no generator: a call site there
# whose callee is in the safe set (`_safe`) is watched no more, for the rest of the process
# (`DISABLE` holds until a global `restart_events()`, which would re-arm other tools' sites
# too and is never called). So a disabled site only ever called a safe callee, and never
# one it was passed: one that calls an author's callable, a function handed to it (as
# `_affine_in`'s and `summation`'s do), or anything else, stays watched.
_QUIET = tuple(f"{_PKG}{p}" for p in ("expr/", "core/", "mobject/values.py", "mobject/animate.py",
                                        "mobject/frame.py", "mobject/lowering.py", "mobject/manim_math.py",
                                        "mobject/guards.py", "mobject/placement.py", "animation/updaters.py"))


_SAFE_MODULES = frozenset({"builtins", "math", "operator", "_struct"})


def _safe(callee) -> bool:
    """A callee that draws nothing whatever it is passed: a constructor, a Python function of
    a `_QUIET` module, a ufunc, a method of a builtin type, or a C function of `builtins`,
    `math`, `operator`, `struct` or numpy outside `numpy.random`."""
    if isinstance(callee, type) or isinstance(callee, np.ufunc):
        return True
    fn = callee.__func__ if isinstance(callee, types.MethodType) else callee
    code = getattr(fn, "__code__", None)
    if code is not None:
        return isinstance(fn, types.FunctionType) and code.co_filename.startswith(_QUIET)
    if type(callee) in (types.MethodDescriptorType, types.WrapperDescriptorType):  # `list.append`, as `x.append` calls
        return getattr(callee.__objclass__, "__module__", None) == "builtins"
    if type(callee) is types.BuiltinFunctionType:
        owner = callee.__self__
        if isinstance(owner, type):  # `object.__new__`
            return owner.__module__ == "builtins"
        if isinstance(owner, types.ModuleType):
            module = owner.__name__
            return module in _SAFE_MODULES or (module.startswith("numpy") and not module.startswith("numpy.random"))
    return False


def _drawn(callee, first):
    """`(generator, method)` where calling `callee` with first argument `first` draws, else
    None: a generator's method other than its state's reads, writes and seeding, bound or
    called with the generator first."""
    gen = callee.__self__ if type(callee) in _BOUND else None
    if isinstance(gen, _GENERATORS):
        name = callee.__name__
    elif isinstance(first, _GENERATORS):
        name = getattr(callee, "__name__", None)
        if not isinstance(name, str) or getattr(type(first), name, None) is not callee:
            return None
        gen = first
    else:
        return None
    return None if name.startswith("__") or name in _NOT_DRAWS else (gen, name)


def _draw_name(gen, name: str) -> str:
    if gen is random._inst:
        return f"random.{name}"
    if gen is np.random.mtrand._rand:
        return f"numpy.random.{name}"
    return f"{type(gen).__name__}.{name}"


@contextlib.contextmanager
def _refusing_draws(fn):
    """Refuses a draw `fn` reaches while it runs, at its line (the author's frame nearest
    the call: a library's draw is named at the author's call into it)."""
    mon = sys.monitoring
    if _WATCHING:  # a trace inside a trace: watched already
        yield
        return
    tool = next((i for i in (3, 4, 2, 0, 1, 5) if mon.get_tool(i) is None), None)
    if tool is None:
        held = ", ".join(sorted({str(mon.get_tool(i)) for i in range(6)}))
        raise RuntimeError(
            f"{_updater_name(fn)} cannot be traced: the trace watches its calls for random draws through "
            f"sys.monitoring, and all six of its tool ids are held by other tools ({held}). Run the build without "
            "the tool that holds them.")
    thread = threading.get_ident()

    def on_call(code, offset, callee, first):
        got = _drawn(callee, first)
        if threading.get_ident() != thread:
            return None
        if got is None:
            if not (code.co_filename.startswith(_QUIET) and _safe(callee)):
                return None
            # a site that calls what it was passed (a parameter, or a closure over one) may
            # be passed a generator's method later: it stays watched
            passed = sys._getframe(1).f_locals.values()
            return None if any(v is callee for v in passed) else mon.DISABLE
        frame = sys._getframe(1)
        while frame is not None and not _author_file(frame.f_code.co_filename):
            frame = frame.f_back
        site = (frame.f_code.co_filename, frame.f_lineno) if frame is not None else _site_of(fn)
        raise UpdaterRefused(
            f"{_updater_name(fn)} draws a random value at {_where(site)} ({_draw_name(*got)}): its step is traced "
            "once, at the compile, so the value drawn there would be held for every frame, where Manim draws a new "
            "one each frame. Draw the values before the timeline into SampledTable(0, T, values), one for each "
            f"frame of the T seconds the updater runs and one more, and read them in the updater"
            f"{'' if _takes_dt(fn) else ', given a dt parameter,'} with sampled(table, t), t the seconds it has "
            "counted (t += dt).")

    mon.use_tool_id(tool, "palladion: random draws in an updater's trace")
    _WATCHING.append(tool)
    try:
        mon.register_callback(tool, mon.events.CALL, on_call)
        mon.set_events(tool, mon.events.CALL)
        yield
    finally:
        mon.set_events(tool, 0)
        mon.register_callback(tool, mon.events.CALL, None)
        mon.free_tool_id(tool)
        _WATCHING.pop()


def _bound(fn, capture, arg_family, split):
    """The updater as the trace runs it: a bound method's `__self__` takes the first
    parameter's path (Manim's copy rebinds it to the play's copy: the plan's path rule),
    a handle as its view in the argument's family, an author's object as a stand-in whose
    handles are views there and whose numbers a play that copies the object forks."""
    from palladion.mobject.handle import Mobject

    name = getattr(fn, "__name__", "the updater")
    if not isinstance(fn, types.MethodType):
        return capture.value(fn, name)
    own = fn.__self__
    capture.check(own, "self", _site_of(fn))
    if isinstance(own, Mobject):
        me = arg_family.view(own)
    elif _author_object(own) or type(own) is types.SimpleNamespace:
        me = capture.made[id(own)][1] if id(own) in capture.made else _Stand(own, capture, "self", arg_family, split)
        capture.made[id(own)] = (own, me)
    else:
        me = capture.value(own, "self")
    return types.MethodType(capture.value(fn.__func__, name), me)


def _as_written(e: Exception, fns, families) -> None:
    """A view's refusal names what the author wrote: the views are `.animate`'s, whose
    messages speak of a chain; met in an updater, the message names the updater, the call
    and its line, and speaks of the updater (rewritten in place, its type kept)."""
    import re
    import traceback

    text = e.args[0] if e.args and isinstance(e.args[0], str) else None
    if text is None or ".animate" not in text:
        return
    new = re.sub(r"`\.animate\.(\w+)`", r"`\1`", text)
    new = new.replace("under `.animate`", "in an updater").replace("in one `.animate` chain", "in one call")
    new = new.replace("the `.animate` chain", "the updater's call").replace("`.animate`", "an updater")
    new = new.replace("in the same chain", "in the same call").replace("in one chain", "in one call")
    frame = next((f for f in reversed(traceback.extract_tb(e.__traceback__)) if _author_file(f.filename)), None)
    if frame is not None and not isinstance(e, _diagnostic_error()):
        site = (frame.filename, frame.lineno)
        call = next(((n, fn) for fam in {id(f): f for f in families}.values() for _, n, line, fn in fam.log
                     if line == site), (None, None))
        upd = _updater_name(call[1] or families[0].current or fns[0])
        what = f"calls {call[0]} at {_where(site)}" if call[0] else f"at {_where(site)}"
        new = f"{upd} {what}: {new}"
    e.args = (new, *e.args[1:])


def _author_file(f: str) -> bool:
    return not (_internal(f) or "site-packages" in f or f.startswith(sys.base_prefix) or f.startswith("<frozen"))


def _diagnostic_error():
    from palladion.ir.diagnostics import DiagnosticError

    return DiagnosticError


def _traced(arg_family, cap_family, capture, split) -> Trace:
    writes: dict = {}
    both: list = []
    log = []
    families = ((arg_family, "argument"), (cap_family, "captured")) if split else ((arg_family, None),)
    chain = arg_family.builder
    paths = {id(fam): path for fam, path in families}
    log += [(paths.get(id(v.__dict__.get("_vs"))), name, line, fn) for v, name, line, fn in arg_family.log]
    for fam, path in families:
        for v, changes in _changes_of(fam, chain):
            calls = _calls_on(fam, v)
            for ch in changes:
                key = (id(ch.node), ch.prop)
                first, grower = capture.credits.get((id(fam), *key), (None, None))
                w = Write(ch.node, ch.prop, v._real, ch, path, False, [line for _, line, _ in calls],
                          origin=grower or first or next((fn for *_, fn in calls if fn is not None), None))
                w.growing = _growing(w)
                w.incremental = any(w.growing)
                if key in writes:
                    both.append((ch.node, ch.prop, writes[key].lines, w.lines, w.origin or writes[key].origin))
                    continue
                writes[key] = w
    return Trace(writes, both, log)


def _credit(arg_family, cap_family, fn, credits: dict) -> None:
    """After `fn`, one of several updaters traced together, has run: each property written
    so far is credited to its updater. A property two updaters write in one call is
    credited to the first whose write makes it advance from its own old value (it carries
    the state membership cuts it to, `_shown`), else to the first that wrote it."""
    chain = arg_family.builder
    for fam in {id(f): f for f in (arg_family, cap_family)}.values():
        for v, changes in _changes_of(fam, chain):
            for ch in changes:
                key = (id(fam), id(ch.node), ch.prop)
                first, grower = credits.get(key, (None, None))
                if grower is None and any(_growing(Write(ch.node, ch.prop, v._real, ch, None, False))):
                    grower = fn
                credits[key] = (first or fn, grower)


def _growing(w: Write) -> tuple:
    """Per component of what `w` writes, whether its traced step reads that component's
    own previous value (the step's parameter for it, or a read of the property, which a
    step reads at the previous frame) other than by passing it through unchanged: a step
    from its own old value (Manim adds an animation's change to it), not one that sets the
    property outright, whatever methods made it. Told by the step's value at two old
    values of the component, every other leaf held (the node's own box and world
    translation moving with its translation): a step that cancels the old value
    (`move_to`, shifting by the target less the centre) sets it outright."""
    from palladion.core.nodes import Components, StepState
    from palladion.expr import const, param, replace_leaves
    from palladion.ir.schema_fb import ExprOp as Op
    from palladion.ir.schema_fb import ExprType as Type

    p = w.node._prop(w.prop)
    n = p.components
    out = w.step(StepState(Components(tuple(param(1 + j) for j in range(n))), param(n + 2), param(n + 1), param(0)))

    def at(old):
        def leaf(e):
            if e.op == Op.Const:
                return None
            if e.type == Type.Bool:
                return const(False)
            if e.op == Op.Param and 1 <= e.index <= n:
                return const(old[e.index - 1])
            t = e.owner if e.op == Op.Read else None
            held = 0.375 + 0.0625 * ((e.index + (t.component if t is not None else 0)) % 7)
            if t is not None and t.node is w.node:
                if t.channel == "property" and t.property == p.pid:
                    return const(old[t.component])
                if w.prop == "translation" and t.channel in ("anchor_box", "points_box"):
                    return const(held + old[t.component % 3])  # its box moves with it
                if w.prop == "translation" and t.channel == "world" and 12 <= t.component < 15:
                    return const(held + old[t.component - 12])
            return const(held)  # any other leaf held at one value

        try:
            return [float(x) for x in replace_leaves(out, leaf)]
        except (TypeError, ValueError, ArithmeticError):
            return None

    base = [0.25 + 0.5 * j for j in range(n)]
    a = at(base)
    grows = []
    for i in range(n):
        moved = list(base)
        moved[i] += 1.75
        b = at(moved)
        if a is None or b is None:  # not evaluated here: taken as a step from its old value
            grows.append(True)
            continue
        through = a[i] == base[i] and b[i] == moved[i]
        grows.append(abs(a[i] - b[i]) > 1e-9 and not through)
    return tuple(grows)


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
    """`(method, (file, line), the updater)` of the author's calls that reach view `v`: on
    it, or on a view whose family holds it."""
    out = []
    for u, name, line, fn in fam.log:
        if u is v or any(m is v for m in _view_family(u)):
            out.append((name, line, fn))
    return out


def _view_family(v) -> list:
    try:
        return list(v.get_family())
    except Exception:
        return [v]


def _snapshot(handle) -> dict:
    """What the trace must leave as it is: every node's authored values in the tree that
    holds `handle`, its properties and its geometry (a path's points), by identity (a
    write replaces the stored object)."""
    top = handle.node
    while top is not None and top.parent is not None:
        top = top.parent
    out = {}
    stack = [top] if top is not None else []
    while stack:
        n = stack.pop()
        out[id(n)] = (n, _authored(n))
        stack.extend(n.children)
    return out


def _authored(n) -> dict:
    out = {k: v for k, v in vars(n).items() if k[:1] != "_" and k not in ("children", "parent")}
    out.update(n.stated_properties())
    return out


def _refuse_reached(handle, before: dict, fn) -> None:
    for n, props in before.values():
        now = _authored(n)
        changed = [k for k in sorted(set(props) | set(now)) if props.get(k) is not now.get(k)]
        if changed:
            raise UpdaterRefused(
                f"{_updater_name(fn)} changes {_node_name(n)}'s {changed[0]} through a name the emitter does not "
                "follow (a library's object holding the handle, a function outside the author's code), so the "
                "change would be made once, now, and never stepped. Give the updater the handle of "
                f"{_node_name(n)} through a closure.")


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
        # (place, label, original value, getter of what is there now, what was put, the updater)
        self.places: list = _Places(self)
        self.current = None  # the updater running, whose places these are
        self.forked: set = set()  # places a play that copies the object clones (`trace`)
        self.owners: dict = {}  # place -> the object it is kept on (messages)
        self.held: set = set()  # (id(view), name) of the handles' attributes copied (`view_held`)
        self.checked: set = set()  # (id(view), name) of the handles' attributes checked (`attribute`)
        self.credits: dict = {}  # (id(family), id(node), prop) -> (first writer, first to make it grow) (`_credit`)
        self.copying: dict = {}  # id of each function whose copy is being made -> `once` at its start (`_function`)
        # edges taken once on the path being copied: a global name of a namespace (`done` in `_copy`)
        # or a container's item (`made` set before its items); a cycle through one ends at its
        # second pass, so `_function` does not count it as a re-entry
        self.once = 0

    def _put(self, place, label: str, original, made, now):
        got = self.inject.get(place)
        put = got if got is not None else made
        self.places.append((place, label, original, now, put))
        return put

    def view_held(self, view, name: str, val, fam):
        """A container or an array the author's code reads from a handle's attribute (`m.history`,
        `self.v`): the trace's copy of it, as a cell's content is (`value`), its places owned by
        the handle and forked where `fam` forks; the view holds the copy from then on."""
        d = view.__dict__
        real = d["_real"]
        if (id(view), name) in self.held:
            return val
        self.held.add((id(view), name))
        orig = real.__dict__.get(name, _GONE)
        if orig is not _GONE:
            self.check(orig, name)  # before `_held` copies it and `_holds_handle` walks it
        if orig is _GONE or not _held(orig) or _holds_handle(orig):  # set by the trace, or the view's own views
            return val
        n = len(self.places)
        made = self.value(orig, name)
        for place, *_ in self.places[n:]:
            self.owners[place] = real
            if fam.forks:
                self.forked.add(place)
        d[name] = made
        return made

    def view_attribute(self, view, name: str, fam) -> None:
        """An attribute the author's code sets on a view (`m.t += dt`, `self.t`): a place,
        state like a cell's, recorded with what it held before (the handle's, or what the
        trace put there); one a play that copies the object forks where `fam` forks."""
        d = view.__dict__
        real = d["_real"]
        place = ("hattr", id(real), name)
        if any(x[0] == place for x in self.places):
            return
        self.places.append((place, name, d.get(name, getattr(real, name, _GONE)), lambda: d.get(name, _GONE),
                            d.get(name, _GONE)))
        self.owners[place] = real
        if fam.forks:
            self.forked.add(place)

    # An iterator the capture meets is refused by name, before anything iterates or calls it
    # (the module's Limits): `value` checks first whatever it rebinds (a cell, a global, a
    # default, a partial's or a bound method's parts, a stand-in's attribute, the items of a
    # list, a tuple and a dict's values it copies), `_bound` a bound `self`, `attribute` a
    # handle's attribute the author's code reads and the items value would walk there,
    # `Family._make` every handle whose view is made and, through `before_view`, the
    # containers on its attributes the view's making iterates.

    def check(self, v, label: str, site=None) -> None:
        """Refuses `v` where a step would advance it (`_unsteppable`), named as `label`, held
        at `site` (`(file, line)`, or a function that finds it; the updater's own line where
        None)."""
        what = _unsteppable(v)
        if what is None:
            return
        fn = self.current
        site = (site() if callable(site) else site) or _site_of(fn)
        raise UpdaterRefused(
            f"{_updater_name(fn) if fn is not None else 'An updater'} holds {label}, {what}"
            f"{f', at {_where(site)}' if site else ''}: a step would advance it, and the step is traced once, at the "
            "compile, so a value taken from it there would be held for every frame, where Manim's call takes the "
            "next one each frame. Put the values before the timeline into SampledTable(0, T, values), one for "
            "each frame of the T seconds the updater runs and one more, and read them in the updater"
            f"{'' if fn is None or _takes_dt(fn) else ', given a dt parameter,'} with sampled(table, t), t the "
            "seconds it has counted (t += dt).")

    def attribute(self, view, name: str, val, site) -> None:
        """An attribute of a handle the author's code reads (underscore ones included), at
        its first read in the trace: `val` and the items `value` would walk in it."""
        if (id(view), name) in self.checked:
            return
        self.checked.add((id(view), name))
        self._within(val, name, site, set())

    def _within(self, v, label: str, site, seen: set) -> None:
        from palladion.mobject.handle import Mobject

        self.check(v, label, site)
        if id(v) in seen or isinstance(v, Mobject):
            return
        seen.add(id(v))
        if type(v) is tuple:
            items = enumerate(v)
        elif isinstance(v, (MutableMapping, MutableSequence)) and _copyable(v):
            items = v.items() if isinstance(v, MutableMapping) else enumerate(v)
        else:
            return
        for k, x in items:
            self._within(x, f"{label}[{k!r}]", site, seen)

    def before_view(self, real) -> None:
        """The containers on `real`'s attributes that the view's making iterates
        (`_Views._rebound`: mappings, sequences and sets, members as they stand), each
        checked before it is iterated: one that is its own iterator would advance."""
        from collections.abc import Mapping, Sequence, Set

        from palladion.mobject.animate import VIEW_BOOKKEEPING
        from palladion.mobject.handle import Mobject

        def walk(v, label, seen):
            if isinstance(v, (Mobject, str, bytes, bytearray)) or not isinstance(v, (Mapping, Sequence, Set)):
                return
            self.check(v, label)
            if id(v) in seen:
                return
            seen.add(id(v))
            for k, x in (v.items() if isinstance(v, Mapping) else enumerate(v)):
                walk(x, f"{label}[{k!r}]", seen)

        for name, val in list(real.__dict__.items()):
            if name not in VIEW_BOOKKEEPING:
                walk(val, name, set())

    def value(self, v, label: str, site=None):
        """What the trace reads in place of `v`, held as `label` at `site` (where the
        author's code names it; the updater's own line where None)."""
        from palladion.mobject.handle import Mobject

        self.check(v, label, site)
        if isinstance(v, Mobject):
            return self.family.viewed(v)
        got = self.made.get(id(v))
        if got is not None:
            return got[1]
        if isinstance(v, types.MethodType):
            out = types.MethodType(self.value(v.__func__, label, site), self.value(v.__self__, label, site))
        elif isinstance(v, functools.partial):
            out = functools.partial(self.value(v.func, label, site), *[self.value(a, label, site) for a in v.args],
                                    **{k: self.value(x, label, site) for k, x in v.keywords.items()})
        elif isinstance(v, types.FunctionType) and _author(v):
            return self._function(v)
        elif isinstance(v, _MUTABLE) and _copyable(v):
            return self._container(v, label, site)
        elif type(v) is types.SimpleNamespace:
            out = _Stand(v, self, label)
        elif type(v) is tuple:
            return tuple(self.value(x, f"{label}[{i}]", site) for i, x in enumerate(v))
        elif isinstance(v, np.ndarray) and v.dtype != object:
            out = v.copy()
            self.places.append((("array", id(v)), label, v, lambda out=out: out, None))
        elif _author_object(v):
            out = _Stand(v, self, label)
        else:
            return v
        self.made[id(v)] = (v, out)  # the original kept alive, so its id is not reused meanwhile
        return out

    def _container(self, v, label: str, site=None):
        """A copy of the author's container, of its own type (a `defaultdict` keeps its
        factory, a `deque` its bound), holding what the trace reads in place of what it
        holds."""
        if isinstance(v, MutableMapping):
            out = copy.copy(v)
            out.clear()
            self.made[id(v)] = (v, out)
            self.once += 1  # an item is an edge taken once (`_function`); raised here, not in a wrapper of
            try:  # `value`, so that each level of a deep container costs `value` alone on Python's stack
                for k, x in v.items():
                    out[k] = self._put(("item", id(v), k), label, x, self.value(x, f"{label}[{k!r}]", site),
                                       lambda out=out, k=k: out.get(k, _GONE))
            finally:
                self.once -= 1
            self.places.append((("keys", id(v)), label, tuple(v), lambda out=out: tuple(out), tuple(v)))
            return out
        if isinstance(v, MutableSet):
            out = copy.copy(v)
            self.made[id(v)] = (v, out)
            self.places.append((("set", id(v)), label, frozenset(v), lambda out=out: frozenset(out), frozenset(v)))
            return out
        out = copy.copy(v)
        out.clear()
        self.made[id(v)] = (v, out)
        self.once += 1  # as for a mapping's items
        try:
            for i, x in enumerate(v):
                out.append(self._put(("item", id(v), i), label, x, self.value(x, f"{label}[{i}]", site),
                                     lambda out=out, i=i: out[i] if i < len(out) else _GONE))
        finally:
            self.once -= 1
        self.places.append((("len", id(v)), label, len(v), lambda out=out: len(out), len(v)))
        return out

    def _function(self, fn):
        """The copy of an author's function (`_copy`). Refused where its making reaches the
        function again through closure cells (and defaults, tuples, bound methods, partials)
        alone, with no edge taken once between (`once`): each pass then takes the same
        path, and the copy would hold a copy of itself without end. A function reached
        again through a global name or a container's item is copied as before: the second
        pass meets the global or the container already taken and ends."""
        if self.copying.get(id(fn)) == self.once:
            code = fn.__code__
            where = _where((code.co_filename, code.co_firstlineno))
            name = fn.__name__ if fn.__name__.isidentifier() else f"the lambda at {where}"
            raise UpdaterRefused(
                f"{_updater_name(self.current) if self.current is not None else 'An updater'} reaches {name} "
                f"(defined at {where}), whose closure reaches {name} itself: the trace copies each function it "
                f"reaches together with what its closure holds, so the copy of {name} would hold a copy of itself "
                f"without end. Define {name} at the top level of its module, where it names itself as a global.")
        outer = self.copying.get(id(fn))
        self.copying[id(fn)] = self.once
        try:
            return self._copy(fn)
        finally:
            if outer is None:
                del self.copying[id(fn)]
            else:
                self.copying[id(fn)] = outer

    def _copy(self, fn):
        code = fn.__code__
        key = id(fn.__globals__)
        space = self.globals.get(key)
        if space is None:
            space = self.globals[key] = (dict(fn.__globals__), set())
        g, done = space
        self.once += 1  # a global name is an edge taken once (`_function`), as a container's item
        try:
            for name in _global_names(code):
                if name in g and name not in done:
                    done.add(name)
                    orig = fn.__globals__[name]
                    at = functools.partial(_named_at, code, name)  # found only for a refusal
                    g[name] = self._put(("global", key, name), name, orig, self.value(orig, name, at),
                                        lambda g=g, name=name: g.get(name, _GONE))
        finally:
            self.once -= 1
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
                cell.cell_contents = self._put(("cell", id(c)), name, content,
                                               self.value(content, name, functools.partial(_named_at, code, name)),
                                               lambda cell=cell: _contents(cell))
                cells.append(cell)
            cells = tuple(cells)
        at = (code.co_filename, code.co_firstlineno)
        defaults = None
        if fn.__defaults__:
            first = code.co_argcount - len(fn.__defaults__)
            defaults = tuple(self.value(d, code.co_varnames[first + i] if first + i >= 0 else "a default", at)
                             for i, d in enumerate(fn.__defaults__))
        out = types.FunctionType(code, g, fn.__name__, defaults, cells)
        if fn.__kwdefaults__:
            out.__kwdefaults__ = {k: self.value(d, k, at) for k, d in fn.__kwdefaults__.items()}
        out.__dict__.update(fn.__dict__)
        self.made[id(fn)] = (fn, out)
        return out

    def kept(self) -> list:
        """`(place, label, original, now, the updater)` for each place the call changed."""
        out = []
        for place, label, original, now, put, fn in self.places:
            got = now()
            if place[0] == "array":
                if not np.array_equal(got, original):
                    out.append((place, label, original, got, fn))
            elif place[0] in ("keys", "set", "len"):
                if got != put:
                    out.append((place, label, original, got, fn))
            elif got is not put:
                out.append((place, label, original, got, fn))
        return out

    def states(self, inject: dict) -> list:
        """`(place, label, what the call left there, the updater)` for each injected place."""
        return [(place, label, now(), fn) for place, label, _, now, _, fn in self.places if place in inject]


_GONE = object()


class _Places(list):
    """`_Capture.places`, each place stamped with the updater running when it was made."""

    def __init__(self, capture):
        super().__init__()
        self.capture = capture

    def append(self, item) -> None:
        super().append((*item, self.capture.current))


_MUTABLE = (MutableMapping, MutableSequence, MutableSet)


def _held(v) -> bool:
    """A value of a handle's attribute the trace copies before the author's code reads it."""
    return isinstance(v, np.ndarray) and v.dtype != object or isinstance(v, _MUTABLE) and _copyable(v)


def _holds_handle(v) -> bool:
    from palladion.mobject.handle import Mobject

    if isinstance(v, np.ndarray):
        return False
    return any(isinstance(x, Mobject) for x in (v.values() if isinstance(v, MutableMapping) else v))


def _copyable(v) -> bool:
    """A mutable container the trace can copy as its own type: Python's, or a library's
    whose `copy.copy` keeps its type (`defaultdict`, `OrderedDict`, `Counter`, `deque`)."""
    if type(v) in (list, dict, set):
        return True
    try:
        return type(copy.copy(v)) is type(v)
    except Exception:
        return False


def _contents(cell):
    try:
        return cell.cell_contents
    except ValueError:
        return _GONE


def _author_object(v) -> bool:
    """An instance of a class of the author's (not a handle, a function or a class)."""
    if isinstance(v, (type, types.ModuleType, types.FunctionType, types.BuiltinFunctionType)):
        return False
    return hasattr(v, "__dict__") and _author_class(type(v))


def _author_class(cls) -> bool:
    module = sys.modules.get(cls.__module__)
    file = getattr(module, "__file__", None) or ""
    return bool(file) and not (_internal(file) or "site-packages" in file or file.startswith(sys.base_prefix))


def _standard(cls) -> bool:
    """A class of Python's standard library, by its module's top-level name
    (`sys.stdlib_module_names`, the same on every build of one Python version): built in, a
    shared library or pure Python alike."""
    return (getattr(cls, "__module__", None) or "").partition(".")[0] in sys.stdlib_module_names


def _unsteppable(v) -> str | None:
    """What `v` is, as a refusal names it, where a step would advance it: a generator, an
    iterator of the standard library's (`_standard`: `builtins`, `itertools`, `csv`, `os`,
    `struct` alike), an io object that can be read (a closed one, or one whose `readable()`
    raises, counted so), an object of a class of the author's that has `__next__`, however
    it got it (`_library_class`; a handle's included), or a builtin method bound to one of
    these (`f.readline`, `it.__next__`); None for anything else (a write-only file,
    `stderr`, and their methods; a third-party library's iterator). Reads the type, its
    module, a bound method's `__self__` and an io object's `readable()` only: nothing it
    does moves `v`."""
    cls = type(v)
    if cls is types.BuiltinMethodType or cls is types.MethodWrapperType:
        own = v.__self__
        what = None if own is None or isinstance(own, (type, types.ModuleType)) else _unsteppable(own)
        return None if what is None else f"the {v.__name__} method of {what}"
    if isinstance(v, io.IOBase):  # one written to consumes nothing; one that cannot say counts as read
        try:
            read = v.readable()
        except Exception:  # closed, or its `readable()` fails
            read = True
        return f"a {cls.__name__}" if read else None
    if not hasattr(cls, "__next__"):
        return None
    if cls is types.GeneratorType or _standard(cls):
        return f"a {cls.__name__}"
    if not _library_class(cls):  # however the class got its `__next__`: defined, inherited, assigned
        return f"a {cls.__name__}, whose class has __next__"
    return None


def _real_of(h):
    """The handle a view (of any family, `mob.live`'s included) is of; `h` itself otherwise."""
    try:
        d = object.__getattribute__(h, "__dict__")
    except AttributeError:
        return h
    return d.get("_real", h)


def _library_class(cls) -> bool:
    """A class of a third-party library's or palladion's, for `_unsteppable`'s test of
    `__next__` only, after the standard library's are refused by name: its module is loaded
    and has a file that is palladion's own, in site-packages or under Python's
    prefix. A class whose module has no file or is not loaded (a notebook's cell, `python
    -c`, stdin, exec'd source) is the author's. (`_author_class`, which the walk of an
    author's object follows, stays narrower.)"""
    module = sys.modules.get(getattr(cls, "__module__", None) or "")
    file = getattr(module, "__file__", None) if module is not None else None
    return bool(file) and (_internal(file) or "site-packages" in file or file.startswith(sys.base_prefix))


_NAMING = frozenset({"LOAD_GLOBAL", "LOAD_NAME", "LOAD_DEREF", "LOAD_CLOSURE", "LOAD_FROM_DICT_OR_DEREF",
                     "LOAD_FROM_DICT_OR_GLOBALS", "STORE_GLOBAL", "STORE_DEREF", "DELETE_GLOBAL", "DELETE_DEREF"})


def _named_at(code, name: str):
    """`(file, line)` where `code` (or a function inside it) first names `name` as a global
    or a closure's cell, else its first line."""
    stack = [code]
    while stack:
        c = stack.pop(0)
        for ins in dis.get_instructions(c):
            if ins.opname in _NAMING and ins.argval == name and ins.positions and ins.positions.lineno:
                return c.co_filename, ins.positions.lineno
        stack.extend(k for k in c.co_consts if isinstance(k, types.CodeType))
    return code.co_filename, code.co_firstlineno


def _author_site():
    """`(file, line)` of the author's frame nearest the caller of the function that calls
    this, or None."""
    f = sys._getframe(2)
    while f is not None and not _author_file(f.f_code.co_filename):
        f = f.f_back
    return (f.f_code.co_filename, f.f_lineno) if f is not None else None


class _Stand:
    """An author's object as a trace reads it: its attributes rebound (`_Capture.value`),
    what the call sets kept here (state, which `_Capture.kept` finds), its methods bound
    to this stand-in."""

    def __init__(self, obj, capture: _Capture, label: str, family=None, forked: bool = False):
        d = object.__getattribute__(self, "__dict__")
        d.update(_obj=obj, _cap=capture, _label=label, _set={}, _family=family, _forked=forked)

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
            return cap.value(getattr(obj, name), f"{d['_label']}.{name}", _author_site())
        orig = obj.__dict__[name]
        fam = d["_family"]
        from palladion.mobject.handle import Mobject

        made = fam.viewed(orig) if fam is not None and isinstance(orig, Mobject) else \
            cap.value(orig, f"{d['_label']}.{name}", _author_site())
        place = ("attr", id(obj), name)
        put = cap._put(place, f"{d['_label']}.{name}", orig, made, lambda name=name: d["_set"].get(name, _GONE))
        self._mine(place)
        d["_set"][name] = put
        return put

    def _mine(self, place) -> None:
        d = object.__getattribute__(self, "__dict__")
        d["_cap"].owners[place] = d["_obj"]
        if d["_forked"]:
            d["_cap"].forked.add(place)

    def __setattr__(self, name, value):
        d = object.__getattribute__(self, "__dict__")
        if name not in d["_set"] and name in getattr(d["_obj"], "__dict__", {}):
            getattr(self, name)  # the place, recorded with what it held
        elif name not in d["_set"]:
            place = ("attr", id(d["_obj"]), name)
            d["_cap"].places.append((place, f"{d['_label']}.{name}", _GONE,
                                     lambda name=name: d["_set"].get(name, _GONE), _GONE))
            self._mine(place)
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


@dataclass
class _Piece:
    write: Write
    start: _Pt
    end: _Pt
    rank: int
    fns: list  # the updaters traced together (for messages)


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


@dataclass
class _Plan:
    clock: _Clock
    planned: list


# The plan of each compile, from `plan` to `emit` (the compile's two hooks).
_PLANS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


_MANIM_CLOCK = ("Manim's frame clock (frame_clock='manim'), whose zero steps, boundary calls and first-frame call "
                "this build does not write for updaters. Build the scene without frame_clock='manim'")


def _refuse_frame_clock(compiler, items, handles) -> None:
    """Under `Scene(frame_clock="manim")`, every updater, attached by a call on a handle or
    by an updater item (`AddUpdater`, `RemoveUpdater`, `ClearUpdaters`), is refused: Manim's
    frame loop steps an updater by zero at each play's first frame and calls it at each
    boundary, which no step clip here writes, so an updater attached by a call over two
    waits would draw a step ahead of the release from the second wait on
    (`updater_manim_clock.out` in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`).
    Names the first in Manim's update order: a call on a handle, else the first item. The
    default clock refuses a `Wait(frozen_frame=...)` (`Compiler._check_frame_clock`), so
    where the scene has one the remedy drops that too, naming each by site: applied as
    worded, it builds. Dropping an explicit `frozen_frame=True` from a wait that is itself a play
    (`Compiler.root_child`) changes what the scene does (Manim holds the updaters over that wait,
    the default clock steps them), so the text says so, and only there: inside a play Manim
    calls the updaters over the wait whatever its argument
    (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/frozen_in_group.out`)."""
    from palladion.timeline.animation import Wait, played

    def sites(ws) -> str:
        return _and([_where(w.site) if w.site is not None else 'an unknown line' for w in ws])

    def a_play(w) -> bool:
        try:
            return played(compiler.root_child(w)) is played(w)
        except ValueError:
            return False

    frozen = [it for it in compiler.items if isinstance(it, Wait) and it.frozen_frame is not None]
    held = [w for w in frozen if w.frozen_frame is True and a_play(w)]  # Manim holds the updaters over these
    remedy = _MANIM_CLOCK + (
        f", and drop frozen_frame=... from {'the Wait' if len(frozen) == 1 else 'each Wait'} at {sites(frozen)}"
        if frozen else "") + (
        f"; on the default clock the updaters step over {'the Wait' if len(held) == 1 else 'each Wait'} at "
        f"{sites(held)}, which frozen_frame=True holds them over in Manim" if held else "") + "."
    for h in handles:
        for e in _events(h):
            if e.kind == "add":
                raise UpdaterRefused(f"{_updater_name(e.fn)} on {h!r} would run under {remedy}")
    for it in items:
        raise UpdaterRefused(f"{it._text()} at {_where(it.site)} changes {it.mobject!r}'s updaters under {remedy}")


def plan(compiler, handles) -> None:
    """The plan phase, which the compile asks through `Mobject._plan_updaters(compiler,
    handles)` after its items' `_plan` and before it writes the animations' clips:
    traces each handle's updaters over each span, classes each write by the animations
    on its object, refuses what this head does not build, and declares to the compile
    what is stepped (`stepped`) and what a live play leaves to the updater (`live`).
    `handles` are the scene's reached handles, in Manim's update order."""
    from palladion.core import timing as T

    _PLANS.pop(compiler, None)
    items = [it for it in compiler.items if isinstance(it, _UpdaterItem)]
    if not items and not any(h.__dict__.get(_LOG) for h in handles):
        return
    if compiler.frame_clock == "manim":
        _refuse_frame_clock(compiler, items, handles)
    clock = _Clock(compiler)
    for it in items:
        _placed(clock, it)
    timed = _timed(clock, handles)
    dt = compiler.core.frame / T.FLICKS_PER_SECOND
    out = _Plan(clock, [])
    ranks: dict = {}
    state = _State(compiler)
    tops = _tops(compiler, handles)
    for h in handles:
        events = timed.get(id(h))
        if not events:
            continue
        segments, windows = _segments(compiler, clock, h, events)
        lists = _Lists(compiler, clock, h, windows)
        for seg_start, seg_end, entries in segments:
            ranks.setdefault(id(h), len(ranks))
            _plan_segment(compiler, clock, h, ranks[id(h)], seg_start, seg_end, entries, dt, state, tops, lists,
                          out.planned)
    _PLANS[compiler] = out


def emit(compiler, handles) -> None:
    """The emit phase, which the compile asks through `Mobject._emit_updaters(compiler,
    handles)` once the animations' clips are written: splits each planned write around
    the spans over which Manim's suspension holds its object (`suspension_spans`), checks each
    piece against the animations that write the same property (`compiler.writers`), and
    writes the step clips, one `Updater` per handle in update order."""
    from palladion.core import Updater

    planned = _PLANS.pop(compiler, None)
    if planned is None:
        return
    clock = planned.clock
    pieces: dict = {}  # (id(node), prop) -> [_Piece]
    drawn = _drawn_elsewhere(compiler)
    written = {(id(pw.write.node), pw.write.prop) for pw in planned.planned}
    for pw in planned.planned:
        w = pw.write
        gaps = _gaps(compiler, clock, pw)
        upd = _who(w, pw.fns)
        _refuse_unplaced_hold(compiler, clock, pw, gaps, upd)
        _refuse_unplain(compiler, clock, pw, upd)
        runs = _hold_runs(compiler, clock, pw, gaps, upd)
        ivs = runs.pieces
        _check_drawn(compiler, clock, pw, ivs, gaps, upd, drawn, written)
        for a, b in ivs:
            _check_writers(compiler, clock, pw, w, a, b, gaps, upd, ivs)
            pieces.setdefault((id(w.node), w.prop), []).append(_Piece(w, a, b, pw.rank, pw.fns))
    updaters = {}
    for (_, prop), ps in pieces.items():
        for group in _composed(clock, ps):
            first = group[0]
            node = first.write.node
            u = updaters.setdefault(first.rank, Updater(key=(float(first.rank),)))
            iv = _span(compiler, clock, first.start, first.end, first.fns[0])
            node.step(prop, [w.step for w in (p.write for p in group)], during=iv, updater=u,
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


def _placed(clock: _Clock, it) -> None:
    """An updater item stands only as a child of the scene's root `Sequential`."""
    from palladion.timeline.animation import Sequential

    root, p = clock.root, clock.parent.get(id(it))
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
    raise UpdaterRefused(f"{it._text()} at {_where(it.site)} {fact}. Put {it._text()} between two children of the "
                         "scene's root Sequential.")


def _timed(clock: _Clock, handles) -> dict:
    """`id(handle)` -> `(event, point)` for every attachment, removal and suspension of the
    handle's updaters, in order: its own calls at the scene's start, in the script's order,
    then the timeline's items in the root `Sequential`'s order, an `AddUpdater` at the
    start of the next child of positive length, a removal at the end of the previous one."""
    from palladion.timeline.animation import Sequential

    out: dict = {}
    for h in handles:
        for e in _events(h):
            out.setdefault(id(h), []).append((e, START))
    kids = clock._children(clock.root) if isinstance(clock.root, Sequential) else []
    for i, k in enumerate(kids):
        if not isinstance(k, _UpdaterItem):
            continue
        if k.kind == "add":
            y = next((y for y in kids[i + 1:] if clock.length(y) != 0), None)
            at = END if y is None else _Pt(y, "start")
        else:
            y = next((y for y in reversed(kids[:i]) if clock.length(y) != 0), None)
            at = START if y is None else _Pt(y, "end")
        event = _Event(k.kind, k.update_function, k.index, k.site, item=True)
        for h in _family(k.mobject, k.recursive) if k.kind == "clear" else [k.mobject]:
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

    runs = [(key, fn, index(a), index(b), site) for key, fn, a, b, site, _ in windows]
    out: list = []
    for k in range(len(pts) - 1):
        entries = sorted(((key, fn, site) for key, fn, a, b, site in runs if a <= k < b), key=lambda e: e[0])
        if not entries:
            continue
        if out and out[-1][1] is pts[k] and [e[1] for e in out[-1][2]] == [e[1] for e in entries]:
            out[-1] = (out[-1][0], pts[k + 1], entries)
        else:
            out.append((pts[k], pts[k + 1], entries))
    return out, windows


class _Lists:
    """Where `h` is on Manim's scene lists (`on_lists`, asked once, and only for a write the
    lists can show: `_shown`), as each of its attachment windows is cut to them: one that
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
        if w is None:
            return s0, s1
        if id(w) not in self.cuts:
            self.cuts[id(w)] = self._window(w)
        got = self.cuts[id(w)]
        if got is None:
            return None
        start = got[0] if clock.le(s0, got[0]) else s0
        end = got[1] if clock.le(got[1], s1) else s1
        return None if clock.le(end, start) else (start, end)

    def _window(self, w):
        clock, h = self.clock, self.h
        if self.got is None:
            self.got = on_lists(self.c, h)
        got = self.got
        _, fn, a, b, site, by_item = w
        spans = [(_edge_pt(self.c, x.on), _edge_pt(self.c, x.off) if _is_edge(x.off) else END, x) for x in got.spans]
        met = [(on, off, x) for on, off, x in spans if not (clock.le(b, on) or clock.le(off, a))]
        if len(met) >= 2:
            _refuse_return(h, fn, site, by_item, met[0][2], met[1][2], met[-1][2])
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
    what = {"begin": "the start", "setup": "the set-up", "end": "the end"}[e.at]
    return f"{what} of {_play(e.item)} at {_where(e.item.site)}"


def _refuse_stopped(h, fn, site, stop) -> None:
    upd, code = _updater_name(fn), _code_name(fn)
    raise UpdaterRefused(
        f"{upd}, attached to {h!r} at {_where(site)}, starts in Manim when {h!r} first comes on the scene, and the "
        f"scene-list model stops before that ({stop.fact}), so this build cannot place it. Write "
        f"{ITEMS['add']}({h!r}, {code}) before the child of the scene's root Sequential that brings {h!r} on, in "
        f"place of {h!r}.add_updater({code}) at {_where(site)}.")


def _refuse_return(h, fn, site, by_item, first: Span, second: Span, last: Span) -> None:
    upd, code = _updater_name(fn), _code_name(fn)
    written = f"{ITEMS['add']}({h!r}, {code})" if by_item else f"{h!r}.add_updater({code})"
    raise UpdaterRefused(
        f"{upd}, attached to {h!r} at {_where(site)}, covers {h!r} leaving the scene at {_edge_text(first.off)} and "
        f"coming back at {_edge_text(second.on)}: Manim calls {upd} while {h!r} is on, not while it is off, and again "
        "from the return with the state it had when it left. This build does not carry an updater across a return. "
        f"Put {ITEMS['add']}({h!r}, {code}) after {_play(last.on.child)} at {_where(last.on.child.site)}, the "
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


def _plan_segment(compiler, clock: _Clock, h, rank: int, s0: _Pt, s1: _Pt, entries: list, dt: float, state,
                  tops: set, lists: _Lists, out: list) -> None:
    """Traces `h`'s updaters in force over [s0, s1), cuts each write the lists can show to
    them (`_shown`, `_Lists`), classes it by the animations that suspend `h` there (this
    module's docstring), declares it to the compile and adds it to `out`."""
    fns = [fn for _, fn, _ in entries]
    sus = [(it, iv) for it, iv in suspenders(compiler, h.node) if not clock.disjoint(it, iv, s0, s1)]
    for it, _ in sus:
        if _is_transform(it):
            fn = _writer_of(fns, h, dt, state)
            _refuse_transform(it, h, _updater_name(fn), next(e[2] for e in entries if e[1] is fn), fn)
    live = [(it, iv) for it, iv in sus if _kind(it, h.node) == "live"]
    frozen = [(it, iv) for it, iv in sus if _kind(it, h.node) == "frozen"]
    plain = trace(fns, h, dt=dt, state=state)
    t = plain
    if live:
        t = trace(fns, h, dt=dt, split=True, state=state)
        under = live[0][0]
        if t.both:
            node, prop, arg_lines, cap_lines, fn = t.both[0]
            raise UpdaterRefused(
                f"{_updater_name(fn or fns[0])} writes {_node_name(node)}'s {prop} through its first parameter (at "
                f"{_lines(arg_lines)}) and through a captured name (at {_lines(cap_lines)}) in one call, while "
                f"{_play(under)} at {_where(under.site)} plays on {h!r}: Manim's copies take the first "
                f"write and the object the second. Write {prop} through the updater's first parameter in every "
                "write.")
        parted = _parted(plain, t)
        if parted is not None:
            parted, fn = parted
            raise UpdaterRefused(
                f"{_updater_name(fn or fns[0])} does not do the same when its first parameter is {h!r} and when it "
                f"is a copy of it, as it is for each copy {_play(under)} at {_where(under.site)} makes while it "
                f"plays on {h!r}: the two traces part at {parted}. Write the updater to do the same with a copy of "
                f"{h!r} as its first parameter as with {h!r} itself.")
    animated = {id(it): {id(n) for n in suspended(compiler, it)} for it, _ in live}
    own = {id(n) for x in h.get_family() if x.node is not None for n in _subtree(x.node)}
    timed = _timed_by_dt(fns, h, dt, state, bool(live), t, own)
    for w in t.writes.values():
        if _top(w.node) not in tops:  # never on the scene: Manim's write there is never drawn
            continue
        fn = w.origin if w.origin is not None else fns[0]
        site = next((e[2] for e in entries if e[1] is fn), entries[0][2])
        p0, p1 = s0, s1
        if _shown(w, own, timed) or _replaced_before(compiler, clock, h, s1):
            got = lists.cut(fn, s0, s1)
            if got is None:
                continue
            p0, p1 = got
        _refuse_after_replacement(compiler, clock, h, p0, fn, site)
        # the path rule (this module's docstring), per live play: through the argument or a
        # bound self, the play's copy where the node is in its animated family (live) and a
        # clone whose changes are dropped elsewhere (split around the play); through a
        # captured name, the object itself, frozen where the play animates it
        through, held, dropped = [], [], []
        for it, iv in live:
            ours = id(w.node) in animated[id(it)]
            if w.path == "argument":
                (through if ours else dropped).append((it, iv))
            elif ours:
                held.append((it, iv))
        splits = list(frozen) + held
        if _follows(w.node, w.prop):
            _refuse_followed(w, _updater_name(fn), site)
        _declare_stepped(compiler, w.node, w.prop)
        if not w.incremental:  # an increment Manim adds to the play's: refused
            for it, _ in through:
                _declare_live(compiler, it, w.node, w.prop)
        out.append(_Planned(w, h, p0, p1, rank, fns, splits, dropped, live, _stateful(w, timed), site))
    for it, _ in live:  # the carrier's updaters run through live copies: no write of theirs stops there
        _declare_live(compiler, it, h.node, None)


def _shown(w: Write, own: set, timed: set) -> bool:
    """Whether the lists can show write `w` (C3's membership, per write): a stateful one
    (`_stateful`), or a foreign one, outside the carrier's own family (`own`). A stateless
    write of the carrier's family, a follower, is the same whenever it is made, and is
    emitted over its whole window."""
    return _stateful(w, timed) or id(w.node) not in own


def _stateful(w: Write, timed: set) -> bool:
    """Whether write `w` is stateful: its step reads its own previous value (`incremental`),
    the frame period (`timed`) or state kept in Python (`reads_state`), or advances that
    state (`fn`). `timed` holds writes of the carrier's family only, so a foreign write that
    reads the frame period and not its own previous value is absolute at every frame and
    carries nothing past a play: not stateful for `_check_drawn`, and shown as foreign by
    membership (`_shown`)."""
    return w.incremental or w.fn is not None or w.reads_state or (id(w.node), w.prop) in timed


def _timed_by_dt(fns, h, dt: float, state, split: bool, t: Trace, own: set) -> set:
    """`(id(node), prop)` of each write of the carrier's family, not incremental, whose
    step reads the frame period: told by tracing again at twice the period (an updater
    that takes `dt` and never uses it in a write is stateless for that write)."""
    keys = [k for k, w in t.writes.items() if id(w.node) in own and not w.incremental and w.fn is None
            and w.origin is not None and _takes_dt(w.origin)]
    if not keys:
        return set()
    again = trace(fns, h, dt=2 * dt, split=split, state=state)
    return {k for k in keys if k not in again.writes or _shape_of(again.writes[k]) != _shape_of(t.writes[k])}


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


def _refuse_transform(it, h, upd: str, site, fn) -> None:
    """An updater on a morph's source across its play, or on a `ReplacementTransform`'s
    source after it (AD15): the object becomes the morph's result, which no step clip may
    write (the engine refuses a step clip on a Morph, with no author's line)."""
    target = getattr(it, "target_mobject", None)
    cls = type(it).__name__
    raise UpdaterRefused(
        f"{upd}, attached to {h!r} at {_where(site)}, steps {h!r}, which {cls}({h!r}, {target!r}) at "
        f"{_where(it.site)} morphs into its result: the emitter steps no morph's result. Put "
        f"{ITEMS['add']}({target!r}, {_code_name(fn)}) after the {cls} at {_where(it.site)}.")


def _replaced_before(compiler, clock: _Clock, h, end: _Pt) -> bool:
    """Whether a `ReplacementTransform` of `h` ends before `end`: a write there, a follower
    included, is cut to the lists, so one after the source left emits nothing."""
    from palladion.morph import ReplacementTransform

    return any(isinstance(it, ReplacementTransform) and it.mobject is h and not clock.le(end, _Pt(it, "end"))
               for it in compiler.items)


def _refuse_after_replacement(compiler, clock: _Clock, h, start: _Pt, fn, site) -> None:
    """A write of an updater attached to a `ReplacementTransform`'s source that runs after
    its play, from `start`, already cut to the source's spans where the lists can show it
    (`_Lists`, followers included: `_replaced_before`): where the read knows the source left
    at the play's end such a write is gone and nothing is refused (Manim never calls it);
    where its span is open at a stop, it is refused here, so the engine's message on a step clip of a morph's result never reaches an
    author. Told by the tree: the write starts at or after the play's end (`clock.le`)."""
    from palladion.morph import ReplacementTransform

    for it in compiler.items:
        if isinstance(it, ReplacementTransform) and it.mobject is h and clock.le(_Pt(it, "end"), start):
            _refuse_transform(it, h, _updater_name(fn), site, fn)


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


def _kind(item, node) -> str:
    """How `item` suspends `node`: "frozen" for an animation group (not a `Succession`),
    which suspends its members' objects before any member copies them, unless every member
    that holds `node` introduces it and no `group=` is given (Manim leaves an introducer's
    object out of the group it suspends); "live" otherwise, the copies running the updaters."""
    from palladion.timeline.composition import AnimationGroup, Succession

    if isinstance(item, AnimationGroup) and not isinstance(item, Succession):
        if item.group is None:
            holding = [a for a in item.animations if _holds(a, node)]
            if holding and all(getattr(a, "introducer", False) for a in holding):
                return "live"
        return "frozen"
    return "live"


def _holds(anim, node) -> bool:
    """Whether `node` is in the family of one of `anim`'s objects."""
    chain = set()
    n = node
    while n is not None:
        chain.add(id(n))
        n = n.parent
    return any(m.node is not None and id(m.node) in chain for m in anim.mobjects)


def _is_transform(item) -> bool:
    from palladion.morph.morphing import Morphing

    return isinstance(item, Morphing) or type(item).__name__.endswith("Transform")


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
    `b` (the tree's, `_Clock.le`; the solved frames' where the check sets the two side by
    side, `_hold_runs`). A gap proved outside the segment is left out; the rest are put in
    order of their starts and swept once, a gap that starts no later than where the write is
    held to joining the hold (overlapping or adjacent) and one proved to start later closing
    it, with a piece between. Every order the sweep needs is proved, or the two points it
    cannot order are returned (`_Runs.unordered`) and no piece is, so no backwards piece
    reaches the timing solve. Order-of-the-starts sort, then one pass: the order is asked a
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


def _point_text(pt: _Pt) -> str:
    """A point of the timeline as the author wrote it."""
    if pt.item is None:
        return f"the scene's {pt.which}"
    site = getattr(pt.item, "site", None)
    return f"the {pt.which} of {_play(pt.item)}" + (f" at {_where(site)}" if site is not None else "")


def _pins(clock: _Clock) -> list:
    """Every `.at` and `.until` on the scene's timeline, as `(item, ".at" | ".until")` in the
    tree's order (an item and its stand-in once). Taken once per compile."""
    from palladion.timeline.animation import played

    got = clock.__dict__.get("_pins")
    if got is None:
        got, seen, stack = [], set(), [clock.root]
        while stack:
            x = stack.pop(0)
            for y in (x, played(x)):
                if id(y) in seen:
                    continue
                seen.add(id(y))
                got += [(y, m) for m, v in ((".at", getattr(y, "_at", None)), (".until", getattr(y, "_until", None)))
                        if v is not None]
            stack[:0] = list(clock._children(played(x)))
        clock.__dict__["_pins"] = got
    return got


def _pins_text(pins: list) -> str:
    return _and([f"the {m} of {_play(x)} at {_where(x.site)}" for x, m in pins])


def _frame_at(compiler, clock: _Clock, pt: _Pt):
    """`pt`'s frame in the build's solve (`Compiler.solved_frame`; the edge of a span
    `suspension_spans` gave, by its interval), or None where it has no interval there."""
    try:
        if pt.item is None:
            return 0 if pt.which == "start" else compiler.solved_frame(clock.root, "end")
        return compiler.solved_frame(pt.iv if pt.iv is not None else pt.item, pt.which)
    except ValueError:
        return None


def _hold_runs(compiler, clock: _Clock, pw: _Planned, gaps: list, upd: str) -> _Runs:
    """The pieces `pw`'s clip runs over (`_runs`, by the tree's order), where every time the
    tree gave them is the build's: the property the check holds to is that no scene builds
    in which a time it took from the tree differs from the time the build's solve gives (an
    `.at` or `.until` can move a time the tree reads as fixed: one that ends an edge inside a
    play from outside it, one on a sibling branch of an ancestor `Parallel`, one after the
    play that the solve meets by lengthening something before it). Where the solve was read,
    each point the pieces are cut at whose time the tree fixes is set against its solved
    frame, and the pieces the tree's order cuts against the pieces the solved frames' order
    cuts; where either differs, or where the tree does not order the points and the
    timeline carries a pin, refused by name with its facts (`_refuse_cannot_tell`). Without
    a solve (the windows route, which no build takes), a write around holds on a timeline
    that carries any pin is refused the same way. Where the tree does not order them on a
    timeline with no pin, an internal error: the tree orders every point of such a
    timeline."""
    if not gaps:
        return _runs(pw.start, pw.end, gaps, clock.le)
    pins = _pins(clock)
    solved = compiler._frames(need=False) is not None
    if not solved and pins:
        _refuse_cannot_tell(pw, upd, pins, "no solve")
    runs = _runs(pw.start, pw.end, gaps, clock.le)
    if runs.unordered is not None:
        if not pins:
            raise RuntimeError(f"internal: the tree does not order {runs.unordered[0]!r} against "
                               f"{runs.unordered[1]!r} on a timeline with no pin (a bug in the updaters' emitter)")
        _refuse_cannot_tell(pw, upd, pins, "unordered", *runs.unordered)
    if not solved:
        return runs
    frame = clock._frame()
    for pt in [pw.start, pw.end, *(p for a, b, _ in gaps for p in (a, b))]:
        t, f = clock.time(pt), _frame_at(compiler, clock, pt)
        if t is not None and (f is None or f not in (int(t // frame), -int(-t // frame))):
            _refuse_cannot_tell(pw, upd, pins, "moved", pt)

    def frames(ps):
        return [(_frame_at(compiler, clock, a), _frame_at(compiler, clock, b)) for a, b in ps]

    def le_solved(a, b):
        fa, fb = _frame_at(compiler, clock, a), _frame_at(compiler, clock, b)
        return fa is not None and fb is not None and fa <= fb

    by_tree = [(a, b) for a, b in frames(runs.pieces) if a is None or b is None or a != b]
    by_solve = _runs(pw.start, pw.end, gaps, le_solved)
    if by_solve.unordered is not None or by_tree != [(a, b) for a, b in frames(by_solve.pieces) if a != b]:
        _refuse_cannot_tell(pw, upd, pins, "moved")
    return runs


def _refuse_cannot_tell(pw: _Planned, upd: str, pins: list, kind: str, pt=None, other=None) -> None:
    """A write around holds whose times this build cannot take from the tree (`_hold_runs`,
    `_refuse_unplain`): refused with its facts and no remedy, naming the holds, the pins and
    their sites. `kind` "no solve": the timeline carries a pin and no solve is read;
    "moved": the solve places `pt` (or the holds) elsewhere than the tree; "unordered": the
    tree does not order `pt` against `other`; "in play": the holder's play, `pt.item`,
    carries the pins. No remedy is offered that no test has built."""
    w = pw.write
    holds = _and([f"{_play(g)} at {_where(g.site)}" for g, _ in [*pw.splits, *pw.dropped]] or ["its holders"])
    base = (f"{upd}, attached to {pw.h!r} at {_where(pw.site)}, writes {w.handle!r}'s {w.prop} around the holds of "
            f"{pw.h!r}'s updaters by {holds}")
    end = "this build cannot place the updater's suspension there."
    if kind == "no solve":
        text = (f"{base}, on a timeline whose {_pins_text(pins)} can move the times of those holds, and no solve is "
                f"read here to tell where they fall: {end}")
    elif kind == "moved":
        moved = f", moved by {_pins_text(pins)}" if pins else ""
        text = (f"{base}, and the solve places {_point_text(pt) if pt is not None else 'those holds'} elsewhere than "
                f"the timeline's tree{moved}: {end}")
    elif kind == "unordered":
        text = (f"{base}, and the timeline's tree does not order {_point_text(pt)} against {_point_text(other)} on a "
                f"timeline whose {_pins_text(pins)} it does not take the times of: {end}")
    else:
        text = (f"{base}, and {_play(pt.item)} at {_where(pt.item.site)}, the play that holds them, carries "
                f"{_pins_text(pins)}, whose times this build does not take from the timeline's tree: {end}")
    raise UpdaterRefused(text)


def _meets(clock: _Clock, item, a: _Pt, b: _Pt, gaps: list) -> bool:
    """Whether `item` plays during the piece [a, b): not proved outside it, nor one of the
    gaps the piece's clip is split around."""
    if any(item is it or clock.within(item, it) for *_, items in gaps for it in items):
        return False
    return not (clock.le(_Pt(item, "end"), a) or clock.le(b, _Pt(item, "start")))


def _drawn_elsewhere(compiler) -> list:
    """`(play, leaf, handle, partner, span)` for each handle a play of the timeline
    draws through another node (its `drawn_elsewhere()`), a lagged group's members included,
    each timed by the leaf that plays it: the walk down from a leaf stops at a `Succession`
    and at another leaf, which the compile places on intervals of their own."""
    from palladion.timeline.animation import played
    from palladion.timeline.composition import Succession

    leaves = [a for a, _ in compiler.leaves] + [a for *_, a, _ in compiler.remapped]
    own = {id(played(a)) for a in leaves}
    out, seen = [], set()
    for leaf in leaves:
        stack = [leaf]
        while stack:
            x = played(stack.pop())
            if id(x) in seen or x is not played(leaf) and (id(x) in own or isinstance(x, Succession)):
                continue
            seen.add(id(x))
            stack.extend(getattr(x, "animations", ()))
            out += [(x, leaf, *d) for d in getattr(x, "drawn_elsewhere", lambda: ())()]
    return out


_PAINT_OPACITY = ("fill_opacity", "stroke_opacity")


def _check_drawn(compiler, clock: _Clock, pw: _Planned, ivs: list, gaps: list, upd: str, drawn: list,
                 written: set) -> None:
    """Reads of what another node draws (this module's docstring), over the pieces `ivs`:
    a `ReplacementTransform`'s source read after its play, a morph's source or
    `TransformFromCopy`'s target read during its play by a stateful write (`_stateful`),
    and a stateful write's read of paint opacity during a fade of the node or an ancestor,
    unless that opacity is held at 0 through the fade; `written` holds `(id(node), prop)` of
    every planned step clip, whose values the compile does not know yet."""
    if not (pw.stateful or any(d[4] == "play_and_after" for d in drawn)):
        return
    from palladion.morph import ReplacementTransform, TransformFromCopy

    reads = _reads(pw.write)
    fn = pw.write.origin if pw.write.origin is not None else pw.fns[0]
    head = f"{upd}, attached to {pw.h!r} at {_where(pw.site)}, reads"

    def attach(it, reading=None):
        r = _root_child(clock, it)
        tail = "" if reading is None else f", reading {reading!r} in it"
        return (f"Attach {upd} with {ITEMS['add']}({pw.h!r}, {_code_name(fn)}) after the {_play(r)} at "
                f"{_where(r.site)}{tail}.")

    for after in (True, False):
        for it, leaf, src, tgt, span in drawn:
            if not (pw.stateful or after) or after and span != "play_and_after":
                continue
            if not any(not clock.le(b, _Pt(it, "end")) if after else _meets(clock, leaf, a, b, gaps)
                       for a, b in ivs):
                continue
            empty = None
            kept = _family_ids(tgt) if after else set()  # the remedy reads the target after the play
            mine = _drawn_nodes(src, tgt, kept)
            if not any(_takes(r, mine) for r in reads):
                empty = next((m for m in _pointless(src, kept) if id(m) in pw.write.reached), None)
                if empty is None:
                    continue
            play = f"{_play(it)}({it.mobject!r}, {it.target_mobject!r}) at {_where(it.site)}"
            if empty is not None:
                if after:
                    raise UpdaterRefused(
                        f"{head} {empty!r} after {play}: Manim's morph leaves {empty!r}, a member of {src!r} without "
                        f"points, holding parts at their places in {tgt!r}, and here it stays empty. "
                        f"Read {tgt!r} in {upd} instead.")
                raise UpdaterRefused(
                    f"{head} {empty!r} while {play} draws it through its morph, and its write carries the value from "
                    f"frame to frame, so it keeps after the play what it read there: Manim's morph fills {empty!r}, a "
                    f"member of {src!r} without points, with parts that move while it plays, and here it stays "
                    f"empty. " + attach(it, tgt if isinstance(it, ReplacementTransform) else None))
            if after:
                raise UpdaterRefused(
                    f"{head} {src!r} after {play}: Manim's {src!r} keeps {tgt!r}'s place and style from then on, "
                    f"and here it keeps its own. Read {tgt!r} in {upd} instead.")
            kept = (f"{head} {src!r} while {play} draws it through its morph, and its write carries the value from "
                    "frame to frame, so it keeps after the play what it read there: ")
            if isinstance(it, ReplacementTransform):
                raise UpdaterRefused(kept + f"Manim's {src!r} moves and restyles in place towards {tgt!r}, and here "
                                     f"it holds its own place and style. {attach(it, tgt)}")
            if isinstance(it, TransformFromCopy):
                raise UpdaterRefused(kept + f"Manim's {src!r} starts at {tgt!r}'s place and style and morphs to its "
                                     f"own, and here it holds its own from the play's first frame. {attach(it)}")
            raise UpdaterRefused(kept + f"Manim's {src!r} moves and restyles in place, and here it holds its own "
                                 f"place and style. {attach(it)}")
    for n, channel, prop in reads if pw.stateful else ():
        x = n if channel == "property" and prop in _PAINT_OPACITY else None
        while x is not None:
            for it in compiler.writers(x, "opacity"):
                if any(_meets(clock, it, a, b, gaps) for a, b in ivs) and \
                        _held_through(compiler, clock, it, n, prop, written) != (0.0,):
                    raise UpdaterRefused(
                        f"{head} {_node_name(n)}'s {prop} while {_play(it)} at {_where(it.site)} fades "
                        f"{_node_name(x)}, and its write carries the value from frame to frame: the fade writes the "
                        f"node's opacity, which a read of {prop} does not include, where Manim's fade changes "
                        f"{prop} itself. {attach(it)}")
            x = x.parent


def _takes(read, mine: set) -> bool:
    """Whether `read`, a `(node, channel, property)` of `_reads`, takes anything of `mine`
    (`_drawn_nodes`): a box read of a node whose subtree holds one, any other read of one."""
    n, channel, _ = read
    return any(id(x) in mine for x in _subtree(n)) if channel.endswith("_box") else id(n) in mine


def _drawn_nodes(handle, partner, kept: set) -> set:
    """The nodes `handle`'s family draws through another node: those of its members'
    subtrees, less those of the members of either family in `kept` (ids of handles drawn
    as themselves)."""
    def nodes(fs):
        return {id(x) for f in fs if f.node is not None for x in _subtree(f.node)}

    both = handle.get_family() + ([] if partner is None else partner.get_family())
    return nodes(handle.get_family()) - nodes(f for f in both if id(f) in kept)


def _family_ids(handle) -> set:
    return set() if handle is None else {id(f) for f in handle.get_family()}


def _pointless(handle, kept: set) -> list:
    """The members of `handle`'s family, those in `kept` left out, whose families hold no
    points: a read of one leaves no `Read` (`_reached`)."""
    return [m for m in handle.get_family()
            if id(m) not in kept and all(f.get_num_points() == 0 for f in m.get_family())]


def _root_child(clock: _Clock, it):
    """The child of the scene's root `Sequential` that holds `it` (`it` itself where it is
    one), after which an updater may be attached (`_placed`); the root where it is no
    `Sequential`."""
    from palladion.timeline.animation import Sequential

    if not isinstance(clock.root, Sequential):
        return clock.root
    p = clock.parent.get(id(it))
    while p is not None and p is not clock.root:
        it, p = p, clock.parent.get(id(p))
    return it


def _held_through(compiler, clock: _Clock, at, node, prop: str, written: set):
    """What `node.prop` holds when `at` starts (`Compiler.held`), where nothing changes it
    while `at` plays: no planned step clip writes it (`written`), and every animation that
    writes it is proved outside that time. Else None."""
    if (id(node), prop) in written:
        return None
    for w in compiler.writers(node, prop):
        if not (clock.le(_Pt(w, "end"), _Pt(at, "start")) or clock.le(_Pt(at, "end"), _Pt(w, "start"))):
            return None
    return compiler.held(node, prop, at=at)


def _check_writers(compiler, clock: _Clock, pw: _Planned, w: Write, a: _Pt, b: _Pt, gaps: list, upd: str,
                   ivs: list) -> None:
    """An animation that writes what a piece steps, beside it: Manim adds an increment to
    it, and an absolute write of an updater overrides it. Where nothing holds the
    carrier's updaters, which of the two a frame shows is AD7's ordering, which this head
    does not decide: the `beside` seam, raised as a refusal reads."""
    h, live = pw.h, pw.live
    for other in compiler.writers(w.node, w.prop):
        if not _meets(clock, other, a, b, gaps):
            continue
        if live:
            if w.incremental:
                raise UpdaterRefused(
                    f"{_play(other)} at {_where(other.site)} writes {w.handle!r}'s {w.prop}, which {upd} "
                    f"advances from its own old value each frame while {_play(other)} plays: Manim adds "
                    f"the two. Play {_play(other)} on {w.handle!r} before {upd} is attached.")
            _live_rule(compiler, other, w.node, w.prop, upd)
        fn = w.origin if w.origin is not None else pw.fns[0]
        plays = [o for o in compiler.writers(w.node, w.prop) if any(_meets(clock, o, a2, b2, gaps) for a2, b2 in ivs)]
        raise WAITING["beside"](
            f"{upd}, attached to {h!r} at {_where(pw.site)}, writes {w.handle!r}'s {w.prop} while "
            f"{_and([f'{_play(o)} at {_where(o.site)}' for o in plays])} {'animates' if len(plays) == 1 else 'animate'} "
            f"it, and nothing holds {h!r}'s updaters there: which of the two a frame shows is not decided here. "
            f"Attach {upd} with {ITEMS['add']}({h!r}, {_code_name(fn)}) after {'it' if len(plays) == 1 else 'the last of them'}.")


def _refuse_unplaced_hold(compiler, clock: _Clock, pw: _Planned, gaps: list, upd: str) -> None:
    """Suspensions the clip should be split around that no span `_gaps` took covers, or
    that only a span over a cluster of leaves the tree does not order against one another
    and whose starts it does not prove equal covers (`_unproved`): where the solve was
    read, V3's `suspension_spans` gives such a cluster the union of its solved intervals,
    which ends at the latest leaf's end, while Manim resumes the updater where it finishes a
    holder: every member of one play, or of a group, at the play's or the group's end (R3,
    R4 of `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`), and a
    `Succession`'s member at its own end, a hand-off that resumes the updater while another
    holder still plays (R5, R1; `unplaced_holds.out` in
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`); without the solve, no span
    (or a live play's drop may cover them: the check knows only that no span names them).
    Refused where two or more are left, listing each, before the write's pieces are checked
    against any writer; a hold whose compiled interval is of a fixed length that rounds to
    no frames is no suspension (`Compiler.brief`, as `suspension_spans` takes it)."""
    unproved = set().union(*(_unproved(compiler, spans) for spans, _ in _suspension_reads(compiler, pw)))
    taken = {id(x) for *_, items in gaps if not all(id(y) in unproved for y in items) for x in items}
    left = [g for g, giv in pw.splits if id(g) not in taken and id(giv) not in compiler.brief]
    if len(left) < 2:
        return
    raise UpdaterRefused(
        f"{upd}, attached to {pw.h!r} at {_where(pw.site)}, is held by "
        f"{_and([f'{_play(g)} at {_where(g.site)}' for g in left])}: these hold {pw.h!r}'s updaters, and this "
        "build places no hold over them. Put the animations listed in one Sequential, in the order they should "
        "play, with no .at or .until on any of them.")


def _release_finish(compiler, clock: _Clock, g):
    """Where the release finishes holder `g` (frozen copies or a live play), resuming its object's updaters
    (V3's suspension runs, R3 to R5, `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`):
    a `Succession`'s member at its own end, the last included (R5); a member of an
    `AnimationGroup` when its group finishes (R4), so a group that is itself a `Succession`'s
    member finishes `g` at the group's end; anything else at the end of its play, the root
    child that holds it (R3; `Compiler.root_child`), which no member's finish outlasts. A
    `_Pt`, or None where the tree does not place `g`."""
    from palladion.timeline.animation import played
    from palladion.timeline.composition import AnimationGroup, Succession

    try:
        child = played(compiler.root_child(g))
    except ValueError:
        return None
    x = played(g)
    while x is not child:
        p = clock.parent.get(id(x))
        if p is None:
            return None
        if isinstance(p, Succession):
            return _Pt(x, "end")
        if not isinstance(p, AnimationGroup):
            break
        x = p
    return _Pt(child, "end")


def _later(compiler, clock: _Clock, a: _Pt, b: _Pt, solved: bool) -> bool:
    """Whether `a` is proved later than `b`: by the times the tree fixes, or by the solved
    frames where the solve was read. Said in a refusal's facts only, never to decide what
    builds."""
    ta, tb = clock.time(a), clock.time(b)
    if ta is not None and tb is not None:
        return ta > tb
    if not solved:
        return False
    fa, fb = _frame_at(compiler, clock, a), _frame_at(compiler, clock, b)
    return fa is not None and fb is not None and fa > fb


def _spans_play(clock: _Clock, g, giv, child) -> bool:
    """Whether holder `g` (over `giv`) plays for the whole of `child`, its play, by the tree:
    it is the play, or it starts with it and ends with it (the same instant, or as long)."""
    from palladion.timeline.animation import played

    if played(g) is played(child):
        return True
    if not clock.same(_Pt(g, "start", giv), _Pt(child, "start")):
        return False
    if clock.same(_Pt(g, "end", giv), _Pt(child, "end")):
        return True
    n, m = clock.length(g), clock.length(child)
    return n is not None and n == m


def _refuse_unplain(compiler, clock: _Clock, pw: _Planned, upd: str) -> None:
    """A stateful write (`_Planned.stateful`) under a holder (frozen copies, `_kind`; under
    live copies a captured write of what the play animates, `_Planned.splits`, or a write
    through the argument outside it, `_Planned.dropped`) builds only in a play where the
    release's one flag for the object is set at the play's start, cleared at the play's end,
    and nowhere between (V3's suspension runs, R1 to R5,
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`), and this build holds the
    write over exactly that: a holder of the write plays for the whole of the play, the root
    child that holds it (`_spans_play`), so its gap covers the play and the flag is set at its
    start; and every suspender of the object there finishes in the release at the play's end
    (`_refuse_early_finish`). The tree's times agree with the solved frames where the solve was
    read. A holder that starts late in its play, with none spanning it, is refused too: no run
    shows the release's flag set late matching this build's steps before it. Every other such
    write is refused by name, the finer shapes waiting for the release's own spans. The one remedy, the holder in a play of its own,
    matches the release per frame but for the named zero step at a wait's entry
    (`shorter_holder.out` and `holder_ends.out` with their builds in
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`, cases (c-ii), (live-ii) and
    (dropped-ii)); a hold of no frame (`Compiler.brief`) alone in its play still takes a
    frame in Manim and none here, so its remedy plays it on its own with a run time of one
    frame (case (brief-1f)). Where the solve was read, the instants the tree proved equal
    are set against their solved frames, and a difference is refused with its facts
    (`_refuse_cannot_tell`). A stateless write is right again from the play's end and builds
    (this module's named differences)."""
    from palladion.timeline.animation import played

    if not pw.stateful:
        return
    holders = [*pw.splits, *pw.dropped]
    solved = compiler._frames(need=False) is not None
    if holders and not solved and _pins(clock):
        _refuse_cannot_tell(pw, upd, _pins(clock), "no solve")
    plain, child_of = set(), {}
    for g, giv in holders:
        try:
            child = compiler.root_child(g)
        except ValueError:
            child = _root_child(clock, g)
        child_of[id(g)] = child
        if _spans_play(clock, g, giv, child):
            if solved:
                for which in ("start", "end"):
                    if _frame_at(compiler, clock, _Pt(g, which, giv)) != _frame_at(compiler, clock, _Pt(child, which)):
                        _refuse_cannot_tell(pw, upd, _pins(clock), "moved", _Pt(g, which, giv))
            plain.add(id(child))
    _refuse_early_finish(compiler, clock, pw, upd, plain)
    for g, giv in holders:
        child = child_of[id(g)]
        if id(child) in plain:
            continue
        inside = [(x, m) for x, m in _pins(clock) if x is child or played(x) is child or clock.within(x, child)]
        if inside:  # "Play <holder> on its own" may not fix a time a pin in its play moves
            _refuse_cannot_tell(pw, upd, inside, "in play", _Pt(child, "start"))
        finish = _release_finish(compiler, clock, g)
        if finish is not None and _later(compiler, clock, finish, _Pt(g, "end", giv), solved):
            facts = (f", which Manim resumes only at the end of {_play(finish.item)} at {_where(finish.item.site)}: "
                     "this build does not yet place the updater's suspension where Manim ends it")
        else:
            facts = (f" in {_play(child)} at {_where(child.site)}, which this build does not prove it plays for the "
                     "whole of: this build places the updater's suspension only where its holder does")
        if id(giv) in compiler.brief:  # a hold of no frame: alone in its play, Manim still draws it a frame
            remedy = (f"Play {_play(g)} at {_where(g.site)} on its own, with a run time of one frame "
                      f"({Fraction(1) / Fraction(compiler.s.frame_rate)} s).")
        else:
            remedy = f"Put {_play(g)} at {_where(g.site)} in a play of its own, a child of the scene's root Sequential."
        raise UpdaterRefused(
            f"{upd}, attached to {pw.h!r} at {_where(pw.site)}, steps {pw.write.handle!r}'s {pw.write.prop} from "
            f"state it carries from frame to frame, and {_play(g)} at {_where(g.site)} holds {pw.h!r}'s "
            f"updaters{facts}. {remedy}")


def _refuse_early_finish(compiler, clock: _Clock, pw: _Planned, upd: str, plain: set) -> None:
    """The release's one suspension flag per object (R1, R5 of V3's suspension runs,
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`): the first finish of any
    suspender resumes the object's updaters. In a play counted plain (`_refuse_unplain`: a
    holder of the write plays for the whole of it, so the flag is set at the play's start and
    the write is held to its end), the flag must also be cleared at the play's end and nowhere
    between: every suspender of the object in that play, at any depth (`suspenders` of the
    carrier's node and of the written node: the write's holders, its live plays, and any
    other play or group of it there), is one the release finishes at the play's end
    (`_release_finish`, R3, R4), by the tree, and where the solve was read its frames agree.
    One it finishes earlier, a `Succession`'s member, is refused by name; where it is a holder
    of the write, with the one remedy, that member in a play of its own, which matches the
    release frame for frame (case
    (beside-succession-dropped-ii) of `holder_ends.out` and `holder_ends_build.out`, in
    `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`); a live play the write steps
    through, whose remedy would meet the refusal of an animation beside a step that advances
    from its own old value, one whose finish the tree does not place, and one whose frames the
    solve places elsewhere, with their facts alone. No finish is taken from the solve."""
    if not plain:
        return
    solved = compiler._frames(need=False) is not None
    seen: set = set()
    nodes = [pw.h.node] + ([pw.write.node] if pw.write.node is not pw.h.node else [])
    for s, _ in (x for n in nodes for x in suspenders(compiler, n)):
        if id(s) in seen:
            continue
        seen.add(id(s))
        try:
            child = compiler.root_child(s)
        except ValueError:
            child = _root_child(clock, s)
        if id(child) not in plain:
            continue
        end = _Pt(child, "end")
        finish = _release_finish(compiler, clock, s)
        if finish is not None and clock.same(finish, end):
            if solved and _frame_at(compiler, clock, finish) != _frame_at(compiler, clock, end):
                _refuse_cannot_tell(pw, upd, _pins(clock), "moved", finish)
            continue
        head = (f"{upd}, attached to {pw.h!r} at {_where(pw.site)}, steps {pw.write.handle!r}'s {pw.write.prop} from "
                f"state it carries from frame to frame, and {_play(s)} at {_where(s.site)} holds {pw.h!r}'s "
                f"updaters in {_play(child)} at {_where(child.site)}")
        if finish is None:
            raise UpdaterRefused(f"{head}, whose finish in Manim this build cannot tell: this build cannot place the "
                                 "updater's suspension there.")
        facts = (f"{head}, which Manim resumes at the end of {_play(finish.item)} at {_where(finish.item.site)}, "
                 f"before the end of {_play(child)}: this build does not yet place the updater's suspension where "
                 "Manim ends it.")
        if not any(s is g for g, _ in [*pw.splits, *pw.dropped]):
            # a live play the write steps through: moved to a play of its own, it still writes what the
            # step advances (`_check_writers`), so no remedy is shown building
            raise UpdaterRefused(facts)
        raise UpdaterRefused(f"{facts} Put {_play(s)} at {_where(s.site)} in a play of its own, a child of the scene's "
                             "root Sequential.")


def _and(names: list) -> str:
    """`names` joined as a list in prose."""
    return names[0] if len(names) == 1 else f"{', '.join(names[:-1])} and {names[-1]}"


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


def _who(w: Write, fns: list) -> str:
    """The updater whose write `w` is, among `fns` traced together, by name."""
    return _updater_name(w.origin if w.origin is not None else fns[0])


def _writer_of(fns: list, h, dt: float, state):
    """The first of `fns` that writes `h`'s family: the updater a refusal of what steps `h`
    names."""
    if len(fns) == 1:
        return fns[0]
    family = {id(n) for x in h.get_family() if x.node is not None for n in _subtree(x.node)}
    t = trace(fns, h, dt=dt, state=state)
    return next((w.origin for w in t.writes.values() if id(w.node) in family and w.origin is not None), fns[0])


def _refuse_two(p: _Piece, q: _Piece) -> None:
    w = p.write
    raise UpdaterRefused(
        f"{_who(p.write, p.fns)} (on {p.write.handle!r}) and {_who(q.write, q.fns)} (on {q.write.handle!r}) "
        f"both write {_node_name(w.node)}'s {w.prop} in one frame, and the emitter composes two updaters of one "
        f"property only where they run one after the other over one span. Write {w.prop} of {_node_name(w.node)} "
        "in one updater.")


def _parted(a: Trace, b: Trace) -> tuple | None:
    """Where trace `b` (the first parameter a copy) parts from `a` (the object itself), and
    the updater there: the first call that differs, else the first write that differs;
    None where they agree."""
    la = [(name, line, fn) for _, name, line, fn in a.log]
    lb = [(name, line, fn) for _, name, line, fn in b.log]
    for x, y in itertools.zip_longest(la, lb):
        if x is None or y is None or x[:2] != y[:2]:
            name, line, fn = x if x is not None else y
            return f"{_where(line)} ({name})", fn
    keys = set(a.writes) | set(b.writes)
    for key in sorted(keys, key=lambda k: (k[1], k[0])):
        wa, wb = a.writes.get(key), b.writes.get(key)
        if wa is None or wb is None or _shape_of(wa) != _shape_of(wb):
            w = wa or wb
            line = (w.lines or [("<unknown>", 0)])[0]
            return f"{_where(line)} ({_node_name(w.node)}'s {w.prop})", w.origin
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


def _tops(compiler, handles) -> set:
    """The trees whose nodes the compile may write: the scene's and those of the handles
    its timeline names (`Compiler.outside`)."""
    out = {id(compiler.core.root)}
    for x in handles:
        if getattr(x, "node", None) is not None:
            out.add(_top(x.node))
    return out


def _play(item) -> str:
    """An animation as the author wrote it: its class, or a `.animate` chain as written."""
    if type(item).__name__ == "AnimationBuilder":
        return f"{item.mobject!r}.animate" + "".join(f".{n}(...)" for n, _, _ in item._calls)
    return type(item).__name__


def _lines(lines: list) -> str:
    return ", ".join(dict.fromkeys(_where(x) for x in lines)) or "an unknown line"


def _install() -> None:
    """The compile's two updater hooks (`Compiler._updaters`), which the SDK leaves empty
    (`mobject.handle`): `plan` and `emit`, filled once this module is imported, each read
    from this module when called."""
    from palladion.mobject.handle import Mobject

    Mobject._plan_updaters = staticmethod(lambda compiler, handles: plan(compiler, handles))
    Mobject._emit_updaters = staticmethod(lambda compiler, handles: emit(compiler, handles))


_install()

__all__ = ["ITEMS", "LATER_ITEMS", "WAITING", "Trace", "UpdaterRefused", "WaitsForV3", "Write", "add_updater",
           "clear_updaters", "emit", "plan", "remove_updater", "resume_updating", "suspend_updating",
           "suspenders", "suspension_spans", "trace", *ITEMS.values()]
