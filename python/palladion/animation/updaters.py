"""Manim's updaters as step clips (C3 AD7, AD13; V5's updater emitter, head 1: the default
frame clock).

A Manim updater, `fn(m)` or `fn(m, dt)`, attached to a handle, becomes V1's step clips
(`Node.step`) on the properties it writes: the build iterates each once a frame and bakes
it. Where it is attached on the timeline (C3's ruling):

- **On the handle, the scene's start.** Manim's names on the handle (`add_updater`,
  `remove_updater`, `clear_updaters`, `suspend_updating`, `resume_updating`) are edits of
  the object before time runs, wherever the script writes them, applied in the script's
  order: Manim's list as it stands before the first play. A removal there undoes only an
  attachment made there. A schedule edit made by an updater that `resume_updating` calls at
  the line is refused there (clause 3): Manim honours it partway through the resume's calls. An
  updater under an ancestor left suspended on its own
  (`suspend_updating(recursive=False)`) is refused (`_refuse_blocked`): Manim's update of the
  ancestor returns before it reaches its members.
- **During the scene, a timeline item.** `AddUpdater(mob, fn, index=None,
  call_updater=False)`, `RemoveUpdater(mob, fn)` and `ClearUpdaters(mob, recursive=True)`
  (`ITEMS`: Manim's method in capitals, the handle first, then Manim's own arguments) are
  leaves of length 0 that write no clip, put nothing on or off the screen and suspend
  nothing. They stand only between children of the scene's root `Sequential`. An
  `AddUpdater` starts its span at the next child of positive length, a removal ends it at
  the previous one. Suspending and resuming during the scene (`SuspendUpdating`,
  `ResumeUpdating`) are a later head's.

**The admission** (C3's ruling (a), binding). An updater builds only where every clause of
`CLAUSES` holds; any other is refused (`Inadmissible`), facts only, naming the first clause
it fails, and the admission is decided for every updater of the scene before any other
refusal of an updater (`_admit`; the reads of a handle's updaters together, as the plan emits
them, are the plan's first, once the items are placed, `_admit_together`; a refusal the plan
makes waits for clause 4's second read and clause 3's read of the bindings, in `emit`). What a decider cannot see either cannot
change a frame of a scene that builds, or a coarse detector refuses it, or it needs code
written to evade the watch, not an authoring idiom (root I1: residue, below).

1. Every write goes through the first parameter to the carrier's own family
   (`_read_alone`): a write through a captured name, outside the family, or of a tracker
   that is not the carrier refuses; so does a method bound to a handle or an author's
   object (its `self` is not told from the first parameter), and a change to a real handle
   or node the author's code touched (`_RealReads.changed`: each touched object by value,
   `_Value`, before its first touch and after the call; one holding a value that cannot be
   read so refuses too). And the trace the plan emits does what the admitted one did: outside
   a live play (whose copies `_parted` reads), the trace with the first parameter the object
   itself, the handle's updaters in force together, does not part from the trace with it apart
   from the captured names (an identity test, `m is a`), and writes nothing the admitted traces
   do not (`_admit_together`).
2. The carrier has a node, on a tree the compile writes (`_tops`).
3. The updater carries no Python state: the capture refuses what it stops at (an iterator,
   a random draw, a schedule verb called in a step, a closure it cannot copy), state the
   call changes (`_Capture.kept`: its copies, and a library's constant it passes through as
   it is, by value), every mutable value it holds (`_Capture.mutables`, `_mutable`: anything
   not proved immutable, an author's object and a library's object among them, a builtin
   method by its receiver, which the trace binds to its copy of a container, a container of
   handles the author set on a handle, whatever the attribute's spelling; read in the trace
   alone and in the trace the plan emits, `_emitted`), a handle outside the object's family
   that an author's private attribute holds as it is, where every other path gives its view, so
   an identity test against it would not hold (`_refuse_unviewed`), a callable
   read from a handle's attribute that is not palladion's own method, met as a captured value
   (`_Capture.view_callable`), a draw or a
   read of the clock (`_c_unshown`: a call into `random`, `numpy.random`, the system's
   entropy, a generator made or read; `time`, `datetime`'s `now`; one handed to C code; what a
   `partial` holds), and a binding it read that the compile's later running of the author's
   code changed (`_refuse_rebound`, at the emit; a handle's own attribute read through a view
   among them, a handle by identity).
4. Strict reads: a step reads only constants, its own family, and nodes outside the zone of
   what updaters write (`_zone`): every node an updater writes, every node whose bindings
   read one (closed over the bindings, and read again over the animations' clips at `emit`,
   `_refuse_clip_reads`), and their boxes and places. A read the trace cannot classify
   refuses: a real handle the author's code touches, itself or through palladion's code it
   called, or a node it touches itself (`_RealReads`), the node behind a view, a handle's
   plain attribute that is not a callable, an expression, a handle or None (`_classified`),
   a view's concrete class (`type(m)`, `m.__class__`: the trace's view's, `_typed`;
   `isinstance` called is left as it is), and `type`, `isinstance`, `id` or `hash` passed as a
   value (`map(type, ms)`; `_refuse_passed_tests`: loaded other than to call it, held under a
   name of the author's, or handed to code that is not the author's Python), which C code may
   apply to views where no call is seen.
5. A stateful updater (it takes `dt`, read as Manim 0.20.1 reads it, `_takes_dt`; or a step
   reads a property it writes other than passing it through or cancelling it exactly,
   `_reads_own`, read of it alone and of a handle's updaters in force together, as Manim runs
   them, `_admit_together`) has no suspender of its family anywhere in the scene, by V3's read or a
   structural walk wider than it (`_held_by`, `_walked`): anything but a class the walk knows
   as a leaf (`_known_leaf`, `_MANIM_LEAVES`) counts as a group, which suspends its family
   whatever its flag and its members'. And no updater's family has a hold the walk finds that
   the scene's lifecycle read (V3's) does not cover (`_refuse_unread_hold`; an item read
   inside a group covers it only where the tree proves it starts and ends with it): the emitter
   splits a write only around the holds the read places, so it refuses every write on that
   carrier, until V3's read covers the walk. A write the handle's updaters make stateful
   together is traced only where they are in force together over the whole of each one's
   attachment window (`_refuse_partly_together`), and no stateful write reads or writes a value
   that a write emitted while its object is not proved on the lists wrote before it starts
   (`_refuse_seeded`; a constant write whose object is on over part of that span aside).
6. An updater whose family a suspender holds (its writes may be split around holds) runs
   on a timeline with no `.at` or `.until` (`_pinned`).

What each decider cannot see, settled:

- Clause 1, a node's private state: (b) a node or handle is reached outside the views only by
  a touch the watch sees (an attribute read, set or deleted: `_RealReads`), and each touched
  object is compared whole by value, a slots object by its slots, after the call. A timeline
  item and an expression are read by identity: (a) an expression refuses assignment, and an
  item is reached only through a touched handle or palladion's modules.
- Clause 3, a name the script rebinds between plays: (a) the script cannot, the timeline is
  whole before the compile and no Python runs once the scene is built, and a rebinding before
  the compile is the value Manim's first play reads too; (b) for the compile's own running of
  the author's code after the trace (a rate function, called at the leaves' emit): every
  binding the trace read is read again at the emit, by value (`_refuse_rebound`). Chosen over
  refusing a name bound twice, which needs the script's source and refuses loops that are
  right. A handle's own attribute read through a view is such a binding (`_Capture.attribute`).
- Clause 3, a change inside a library object's containers: (b) a library's object held is
  refused as Python state (`_mutable`), and a library's constant passed through as it is is
  compared by value after the call.
- Clause 3, a draw outside the known generators, and the clock: (b) the trace watches every
  call the author's code or a library's makes (`sys.monitoring`) and refuses a draw or a
  read of the clock (`_c_unshown`). Any other C code is read as giving the same value for
  the same arguments (a, root I1: a step that reads a changing file or socket is not an
  authoring idiom).
- Clause 3, an author's object's property run on the object itself: (a) an author's object
  the trace stands in for is refused as Python state (clause 3's `mutables`), whatever its
  properties do; a property's draw or read of the clock is refused by the watch above.
- Clause 4, reads the trace cannot classify: (b) `_RealReads`, the node behind a view, and
  `_classified`, above. Every other value a step reads is a constant of the scene's time (a)
  : clause 3 refuses held mutable state and a change the call or the compile makes, and no
  Python runs while the scene plays.
- Clause 5, a class Manim builds as a group under another name: (b) inverted, only a known
  leaf is read as a leaf.

Residue (#2), each needing code written to evade the watch, not an authoring idiom (root I1):

- A library module's container changed in place by a step (`np.__all__.append(...)`): a
  library's module or class is compared by identity, since palladion's own caches
  (`palladion.expr`'s `_INTERN`, `UFUNCS`) change as any step makes expressions.
- The clock or a draw reached through C code calling C code (`map(operator.call,
  [time.time])`, a callable taken during the step and handed inside data): Python's call
  events report calls made from Python code only. So too `type`, `isinstance`, `id` or `hash`
  fetched by name during the step (`getattr(builtins, "type")`) or returned by a helper of the
  author's that names it only to return it (`def key(): return type`), and handed on other
  than as a C callable's first argument: only code that makes a call the watch sees is read
  for these names.
- A node taken from palladion's private module state and handed to palladion's own code,
  which reads or writes it unwatched (the watch sees nodes touched by the author's code
  itself; palladion's code touches nodes for every view).

Outside the trust model, dismissed under root I1 and not residue: a refusal of this module
that the script or the updater catches, after which the build goes on (a `resume_updating`
whose refusal the script catches, so the members it marked resumed keep running; an updater
that raises its own error over the refusal). An author does not build on past the build's
own refusal.

Clause 3's stops end the trace before clause 1 is decided, so "the first clause" is the
first one found. Clause 6 takes any suspender of the family as a gap (wider than the gaps).
Statefulness is the updater's, not its write's, so a stateless write of a stateful updater
is cut to the lists as stateful; a write the handle's updaters together make stateful
(`_Together.stateful`: each stateless alone, one reading what another writes) is cut so too.

A follower of a follower would compose within a frame by construction (one `Updater` per
handle, keyed by update order, so a later handle's step reads the earlier one's value of
this frame: `emit`, and `Node.step`), but clause 4 refuses it: the admission holds only what
is pinned by runs. Two handles' writes of one property compose as one step clip, in which a
read is taken at the previous frame: a later write that reads the property, or the box or
place of the node (or of one above or below it), which an earlier one moves in that frame, is
refused (`_refuse_stale`: `set_x` lowers through the box).

**The admitted forms**, each pinned by a release run (`admitted.out`, `admitted_build.out` in
`docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`), on the default clock:

- A follower of an animated object (`m.next_to(y, UP)`): equal to the release but frame 0, the
  named first-frame difference below.
- A step that advances by `dt` with no suspender of its family (`m.shift(RIGHT * dt)`), and a
  tracker incrementing itself (`m.increment_value(dt)`): equal to the release until the next
  play's entry, then one step ahead of it, the engine's meaning (one step a frame; Manim's
  zero step at a play's first frame is no event here), a named difference.
- A tracker copying one no updater writes (`v.set_value(t.get_value())`): equal every frame.

Under `Scene(frame_clock="manim")` none builds: every updater is refused there
(`_refuse_frame_clock`), since this head writes no zero step.

**Two phases**, one per hook of the compile's (`Mobject._plan_updaters` and
`Mobject._emit_updaters`, each handed the scene's reached handles in update order).
`plan`, after the items' `_plan` and before the animations' clips, admits the scene's
updaters, traces each handle's updaters over each span, classes each write and declares to
the compile what it steps (`stepped`) and what a live play leaves to the updater (`live`).
`emit`, once the animations' clips are written, reads clause 4 again over them, splits each
step clip around the spans the compile's freeze holds (`suspension_spans`), checks it
against the animations that write the same property (`compiler.writers`) and writes it.

**What an updater writes.** The updater runs once, at the compile, on views of the
handles it reaches (`mobject.animate`'s views, read live): its first parameter is a view
of the attached handle, `dt` the frame period, and every handle it names through a
closure, a global, a default or a container a view as well. Each view records its edits,
and each edited property of each node becomes one step clip whose step is that edit
applied to the property's value at the previous frame (`s.value`); a read of another
handle is the engine's at the frame being stepped (V1's read rule). All of one handle's
updaters in force together are traced as one call, in attach order, as Manim runs them
(`Mobject.update`); handles step in Manim's update order (the scene's objects as added,
each family top down), one `Updater` per handle (`Updater(key=...)`).

**On the scene lists.** Manim calls no updater of an object off its scene lists, which
shows only in a stateful write: each one, per property, is cut to where its object is on
the lists, as V3's scene-list model gives it (`on_lists`, every edge taken from the read,
`_Lists`): a window that meets no span the model knows emits and declares nothing for it;
one that meets one steps over the two's intersection; one that covers a return (two spans)
is refused. A segment never spans two attachment windows (a clear and a reattachment at one
point stay two). Where the model stops before the object first comes on, a call on the handle is
refused and an `AddUpdater` item is taken where it stands. A stateless write is the same
whenever it is made: it is emitted over the whole window, whether its object enters late,
leaves, returns or the model stops; while the object is off it is not drawn, and a stateful
write that would start from what it wrote there is refused (`_refuse_seeded`). Its last write
stays in force after the window, so a window that ends before the scene's end with its object
not proved on over its last frame, the object then possibly coming on, is refused
(`_refuse_stranded`).

**Under an animation on its object** (AD7; Manim suspends an object's updaters for an
animation that plays on it, and the animation's copies may run them). Only a stateless
updater reaches here (clause 5), and only through its first parameter (clause 1):

- Live copies (a top-level animation, a `Succession`'s member, a group whose every member
  holding the object introduces it, no `group=` given): a write of the play's animated
  family (`suspended`) is the play's copy's and steps on through the play, unsplit; a write
  of anything else of the family is Manim's clone's, whose changes the play's end drops,
  and is split around the play.
- Frozen copies (a member of `AnimationGroup`, `LaggedStart`, `LaggedStartMap`, which
  suspend their members' objects for the group's whole span, an introducer's object left
  out where no `group=` is given): every clip of the updater is split around the group's
  span and resumes from its end value.
- Refused, each ending with its one remedy: a trace that differs between the argument as
  the object and as a copy (`_parted`: an identity test, a handle from the argument kept
  for a later frame); a write through the argument that sets a property and passes through a
  component the live play changes (`_refuse_passed`: `set_x` under a rise; the play's change
  of the property is dropped whole); an updater on a morph's source across its play, or on a
  `ReplacementTransform`'s source after it; plays that hold the object's updaters where the
  compile places no hold over them (`_refuse_unplaced_hold`); an updater that writes what an
  animation writes while nothing holds its own updaters (`_check_writers`). Refused with its
  facts: pieces the tree does not order (`_refuse_unordered`).
- `call_updater=True` on an `AddUpdater` is refused: Manim's call at the attachment falls
  between two plays, which this head does not write. On the handle it is a base edit.

**Named differences** (stated where an author meets them):

- A captured read of the animated object, and a follower whose source a later animation
  of the same play moves, are read at the frame here, a frame behind in Manim (AD13).
- Manim calls every updater once with a zero step on the first frame of each play, and
  once more at each later boundary between plays. A step that advances by `dt` shows it:
  here it is one step ahead from each later play's first frame (`admitted.out` and
  `admitted_build.out`, cases (step) and (counter), in
  `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`). Head 2 restores those calls
  under `frame_clock="manim"`.
- On the default clock, an updater's first write in a window shows one frame after the
  window starts, whether by its attachment or by its object's entry onto the scene's lists;
  Manim shows it on that frame. It
  is seen where the value in force differs from the function's first write (an absolute
  follower attached away from its target; `admitted_build.out`, case (follower), frame 0),
  and in a write cut to the lists that a recurrence makes, one updater's or a handle's
  updaters' together, which is one step behind from the entry (`feedback.out` and
  `feedback_build.out`, cases (feedback) and (single), frames 10 on, in
  `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`). Head 2 removes it under
  `frame_clock="manim"`.
- A stateless write split around a play member shorter than its play, under frozen copies
  (`AnimationGroup(Indicate(x))` beside a longer member), follows again from the member's
  end, where Manim holds it to the play's end, and equals the release from there (in
  `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`: `shorter_holder.out` and
  `shorter_holder_build.out`, case (d)).
- A step that advances from its own value without taking `dt` (`m.shift(RIGHT * 0.1)`) is
  called every frame of a lone `Wait` here; Manim's lone wait is static and calls it on none.
  The default clock keeps true time and its own stepping, a static wait being a departure of
  Manim's frame clock only (`docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md`, section
  1, and B8's default-clock meaning): Manim's skip is a shortcut over frozen frames, and parity
  with it is `frame_clock="manim"`'s, refused in this head.
- After a `Succession` hands a frozen holder off, this build would first step the updater on
  the frame after the hand-off, where Manim steps it on the hand-off frame itself
  (`holder_ends.out` and `holder_ends_build.out`, cases (handoff) and (handoff-end), in the
  same directory); a stateless write follows again from the frame after it.

**Named differences past a model stop**, in a stateful write only:

- Where the scene-list model stops while the object is on (a span still open at the
  stop), no exit past it is seen: the write steps to its removal or the scene's end,
  through a removal Manim would stop it at.
- An object that left before a stop and comes back after it is taken as off from its exit,
  so the write does not resume on its return (returns of a `dt` holder are 0 in V10's
  population of Manim scenes).

**Incremental**, per component of a written property: its traced step reads that
component's previous value other than by passing it through (`_growing`), whatever
methods made it; `move_to` sets a position outright, `shift` and `set_x(get_x() + dt)`
advance it. It names the updater's increment to an animation's change.

**Limits.** A random draw the trace reaches (a module function of `random` or
`numpy.random`, a method of a `Generator`, `RandomState`, `BitGenerator` or
`random.Random`, called by the updater or inside a library it calls) is refused at its line
(`_refusing_draws`), and so is an iterator the capture meets (`_unsteppable`); a draw
outside those generators (`os.urandom`, `uuid.uuid4()`) or from C code is not seen, and an
iterator of a third-party library's class passes as a constant. A property of an author's
object runs on the object itself during the trace (`_Stand.__getattr__`). A child pinned
inside a `Parallel` holds its group past what `length` gives it, which clause 6 refuses
wherever the updater's family is held.

**Reads of what another node draws.** An updater's read of a handle is a read of that
handle's own node, and some animations draw a handle through another node, which the read
does not see (the plays declare it, `drawn_elsewhere()`). A stateful write carries what it
read past the play, so it is refused there, each refusal ending with its one remedy
(`_check_drawn`); a stateless follower is right again once the play ends, and stays a named
difference:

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
  fade of its node or an ancestor: the fade writes the node's opacity, which those reads do
  not include, so it is refused unless that opacity is held at 0 through the fade. A read
  of place or size (`get_center()`, `get_width()`) follows a fade's shift, a grow and a
  `Create`.

A member of the drawn handle without points (an empty `VGroup()`) leaves no read when
read, where Manim's morph fills it with moving parts (`grown_member.out` and
`grown_member_copy.out` in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/`): an updater
that reaches one is refused as a read of it. After the play a read of a member the pair
share reads where it is drawn here, where Manim's, shared in another slot, stays at the
place of the member the release pairs it with (`shared_swapped.out` in the same directory).

**Seams.** What V3's compile does not give yet is asked through one function each,
raising its own `WaitsForV3` subclass (`WAITING`): which items suspend a node and over
what span (`suspenders`); the spans over which Manim's suspension holds an object,
clustered as the freeze clusters, which a step clip is split around (`suspension_spans`);
the nodes a suspending item animates (`suspended`, which this base already answers); where
an object is on Manim's scene lists (`on_lists`, V3's read of its scene-list model, whose
result types `Edge`, `Span`, `OnLists` and `STOPPED` are this module's until V3's land); the
live rule that drops an animation's own change of a property an updater writes through its
argument (`live`). An animation beside an updater on another object that writes what the
updater writes waits for the compile too (`beside`). A step of a property whose authored
value follows an expression is refused (`_refuse_followed`). The compile's two hooks are
V3's too: until they land, nothing calls `plan` and `emit`.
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
    """An updater the emitter refuses: the message states the facts, and ends with the one
    thing to do where doing it builds."""


# The admission (C3's ruling (a)): an updater builds only where every clause holds, decided
# for every updater of the scene before any other refusal of an updater (`_admit`).
CLAUSES = {
    1: "every write goes through its first parameter to its carrier's own family",
    2: "its carrier has a node, on a tree the compile writes",
    3: "it carries no Python state",
    4: "it reads only constants, its own family, and nodes that no updater writes or follows",
    5: ("a stateful updater's family has no suspender in the scene, and no updater's family has a hold the "
        "scene's lifecycle read does not cover"),
    6: "an updater whose family a suspender holds runs on a timeline with no .at or .until",
}


class Inadmissible(UpdaterRefused):
    """The admission's refusal, facts only: `clause` the first clause of `CLAUSES` that
    fails."""

    def __init__(self, text: str, clause: int):
        super().__init__(text)
        self.clause = clause


def _inadmissible(clause: int, who: str, facts: str) -> Inadmissible:
    """The admission's refusal of `who` (the updater, and where it is attached when known)
    by `clause`, stating `facts`."""
    return Inadmissible(f"{who} is not admitted: clause {clause} ({CLAUSES[clause]}) fails: {facts}.", clause)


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
    so the compile writes no clip of the animation's there. V3's `Compiler.live` does
    that for a declared item (`_declare_live`, asked in the plan phase), so the item is
    no writer here; this is reached only by a compile that wrote the item's clip despite
    the declaration, which would overlap the step clip."""
    raise WAITING["live"](f"{_play(item)} writes {_node_name(node)}'s {prop}, which {updater} sets each "
                          "frame, and the compile wrote the play's own clip of it though the play was declared live (AD7)")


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
    """Manim 0.20.1's test, exactly (`Mobject.update`, `add_updater`): the step goes to a
    parameter named `dt` of `inspect.signature(fn)`, so a `functools.partial` is read with
    its bound arguments taken off, a bound method without its `self`, and `*args` or
    `**kwargs` take no step. Where the signature cannot be read, Manim's call raises, and so
    does this (the admission refuses it, clause 5)."""
    return "dt" in inspect.signature(fn).parameters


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


# `.now`: `(the handle, the call's site, the updater)` while `resume_updating` makes its calls at the
# line; a schedule edit one of them makes is refused there, at the author's line (`_refuse_in_step`,
# which keeps it as `.refused`, raised again should the updater catch it)
_RESUMING = threading.local()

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
    resuming = getattr(_RESUMING, "now", None)
    if resuming is not None:  # an updater resume_updating calls at the line
        top, at, fn = resuming
        _RESUMING.refused = _inadmissible(
            3, _updater_name(fn), f"it calls {method} on {d.get('_real', handle)!r} at {_where(call_site())}, while "
            f"resume_updating at {_where(at)} calls the updaters of {top!r}: Manim honours that edit partway through "
            "the resume's calls, which this build reads whole before making them")
        raise _RESUMING.refused
    fam = d.get("_vs")
    view = _Family is not None and isinstance(fam, _Family)
    stepping = getattr(_STEPPING, "traces", ())
    if not view and not stepping:
        return
    fn = stepping[-1].current if stepping else fam.current  # the step running, else the view's last
    raise _inadmissible(3, _updater_name(fn) if fn is not None else "An updater",
                        f"it calls {method} on {d.get('_real', handle)!r} at {_where(call_site())}, which changes "
                        "the updaters' schedule, Python state Manim honours from the next call")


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
    `recursive`, its members' too) run again, and Manim's calls at the resume run them now,
    as base edits, in Manim's order (`_resume_calls`: with `recursive`, each member's own
    resume first, then the object's `update(dt=0)` over its family). Returns `handle`."""
    _refuse_in_step(handle, "resume_updating")
    site = call_site()
    family = _family(handle, recursive)
    for h in family:
        _record(h, _Event("resume", None, None, site))
    for h, fn in _resume_calls(handle, recursive, lambda x: x.submobjects, _attached_now):
        _RESUMING.now, _RESUMING.refused = (handle, site, fn), None
        try:
            _call_now(h, fn)
        finally:
            _RESUMING.now, refused, _RESUMING.refused = None, _RESUMING.refused, None
        if refused is not None:  # a schedule edit from the call, refused at this line, though the updater caught it
            raise refused
    return handle


def _resume_calls(top, recursive: bool, members, attached) -> list:
    """`(handle, updater)` for each call Manim 0.20.1's `resume_updating(recursive)` makes, in
    its order: with `recursive`, each member resumes first (its own resume, recursively,
    calling its family), then `update(dt=0, recursive)` of the object calls its updaters and
    then each member's family; without, the object's updaters alone. Every object it reaches
    is resumed by then, so none is skipped as suspended. `members(h)` are `h`'s members as
    Manim's list holds them, `attached(h)` its updaters in list order."""
    out: list = []

    def update(h) -> None:
        out.extend((h, fn) for fn in attached(h))
        if recursive:
            for m in members(h):
                update(m)

    def resume(h) -> None:
        if recursive:
            for m in members(h):
                resume(m)
        update(h)

    resume(top)
    return out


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
            if name == "node" and not _internal(sys._getframe(1).f_code.co_filename):
                # the node behind a view is the engine's, read as it stands at the compile wherever the author's
                # code takes it (clause 4): palladion's own code reads it unwatched
                fam = object.__getattribute__(self, "__dict__").get("_vs")
                cap = fam.capture if isinstance(fam, _Family) else None
                if cap is not None and cap.unclassified is None:
                    f = sys._getframe(1)
                    cap.unclassified = (f"the node behind {object.__getattribute__(self, '__dict__')['_real']!r}",
                                        (f.f_code.co_filename, f.f_lineno), "the engine's, whose values it would "
                                        "read as they stand at the compile, not at the frame")
                return val
            if name == "__class__":  # the view's class, not the object's: a read the author's code writes (an
                f = sys._getframe(1)  # `isinstance` asks it from C, at a call, and is left as it is)
                if _author_file(f.f_code.co_filename) and _loads_attr(f, name):
                    _typed(self, f"{object.__getattribute__(self, '__dict__')['_real']!r}.__class__",
                           (f.f_code.co_filename, f.f_lineno))
                return val
            if name[:1] == "_" and (name in VIEW_BOOKKEEPING or len(name) > 4 and name[:2] == name[-2:] == "__" and
                                    name not in object.__getattribute__(self, "__dict__")["_real"].__dict__):
                return val  # the view's own, and Python's special names (`__xs`, and one set on the handle: checked)
            f = sys._getframe(1)
            if not _internal(f.f_code.co_filename):
                fam = object.__getattribute__(self, "__dict__").get("_vs")
                cap = fam.capture if isinstance(fam, _Family) else None
                site = (f.f_code.co_filename, f.f_lineno)
                if cap is not None:  # before anything probes it
                    cap.attribute(self, name, val, site)
                if name[:1] != "_" and isinstance(fam, _Family) and callable(val):
                    fam.log.append((self, name, site, fam.current))
                if cap is not None and callable(val) and not _sdk_method(val, self):
                    return cap.view_callable(self, name, val, site)
                real = object.__getattribute__(self, "__dict__")["_real"]
                if cap is not None and _held(val) and not (name[:1] == "_" and _sdk_attribute(real, name)):
                    return cap.view_held(self, name, val, fam)  # held state whatever its spelling
                if cap is not None and name[:1] == "_" and not _sdk_attribute(real, name):
                    _refuse_unviewed(cap, real, name, val, site)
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


def _refuse_unviewed(cap, real, name: str, val, site) -> None:
    """A handle's private attribute of the author's holds the handles outside the object's
    family as they are (`_Views._bind`), where every other path the trace reads gives their
    views: a test of identity (`is`, `in`, `id`) between the two never holds there and does in
    Manim. Refused where the attribute's value holds such a handle (clause 3: the trace does
    not stand in for what it holds)."""
    from palladion.mobject.handle import Mobject

    seen: set = set()

    def found(v):
        if isinstance(v, Mobject):
            return v if _view_of_trace(v) is None else None
        if id(v) in seen or isinstance(v, (str, bytes)) or not isinstance(v, (tuple, list, set, frozenset, dict)):
            return None
        seen.add(id(v))
        return next((h for h in map(found, v.values() if isinstance(v, dict) else v) if h is not None), None)

    h = found(val)
    if h is not None:
        fn = cap.current
        what = f"{h!r} itself" if val is h else f"a {type(val).__name__} holding {h!r}"
        raise _inadmissible(3, _updater_name(fn) if fn is not None else "An updater",
                            f"it holds {real!r}.{name}, {what}, at {_where(site)}, "
                            f"which the trace holds as it is, beside its view of {h!r} everywhere else, so a test of "
                            "its identity there does not read what Manim's does")


def _family_views():
    from palladion.mobject.animate import _Views

    class Family(_Views):
        """One family of views of one trace: the argument's, or the captured names'."""

        def __init__(self):
            super().__init__(captured=False, builder=_Chain())
            self.log: list = []  # (view, method, (file, line), the updater) the author's code reached
            self.current = None  # the updater running
            self.capture = None  # the trace's `_Capture`, where an attribute the author sets is state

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
    growing: tuple = ()  # per component: whether its step reads its own previous value (`_growing`)
    through: tuple = ()  # per component: whether its step gives its previous value unchanged (`_growing`)
    origin: object = None  # the updater whose write it is, among those traced together
    reached: frozenset = frozenset()  # id of each handle the call reaches by argument or capture (`_reached`)

    def step(self, s):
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
    log: list  # (path, method, (file, line), the updater) of every call the author's code made on a view


def trace(fns, handle, *, dt: float, split: bool = False) -> Trace:
    """Runs `fns` (a handle's updaters, in order) once on views of `handle` and of what
    they capture, with `dt` the frame period, and gives each property of each node they
    write as a `Write`. With `split`, the first parameter's views and the captured names'
    are apart, as Manim's copies are from the object (`m is d` is False), and each write
    is told by its path; without, they are one object, as outside a play. Asked only of
    admitted updaters (`_admit`), each of which keeps no state in Python alone, so neither
    do they together."""
    fns = list(fns) if isinstance(fns, (list, tuple)) else [fns]
    run = _run(fns, handle, dt, split)
    kept = run[2].kept()
    if kept:
        raise RuntimeError(f"internal: {_updater_name(kept[0][4])} keeps {kept[0][1]} in Python, traced with the "
                           "updaters of its handle, after the admission took each of them alone")
    return _reached(_traced(*run), run)


def _reached(t: Trace, run) -> Trace:
    """`t` with each write's `reached`: the handles of the run's views, the argument's family
    and each handle its updaters capture, with theirs. A read of a handle without points
    leaves no `Read` (a view's box of nothing is the origin), so what was reached is what
    `_check_drawn` refuses a pointless member by."""
    reached = frozenset(id(v.__dict__["_real"]) for fam in run[:2] for v in fam.views.values())
    for w in t.writes.values():
        w.reached = reached
    return t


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


def _run(fns, handle, dt, split) -> tuple:
    if not hasattr(sys, "monitoring"):  # before the capture: its refusals name a line by 3.11's positions
        v = sys.version_info
        raise RuntimeError("tracing an updater needs Python 3.12 or later (sys.monitoring); "
                           f"this is {v.major}.{v.minor}")
    arg_family = _new_family()
    cap_family = _new_family() if split else arg_family
    cap_family.log = arg_family.log  # one log, in call order (`_parted` compares the order)
    capture = _Capture(cap_family)
    arg_family.capture = cap_family.capture = capture
    capture.current = fns[0]  # the handle's attributes are each updater's: the first holds them first
    capture.arg = handle
    arg = arg_family.view(handle)
    outer = getattr(_STEPPING, "traces", ())
    _STEPPING.traces = (*outer, capture)
    try:
        for fn in fns:
            arg_family.current = cap_family.current = capture.current = fn
            g = _bound(fn, capture, arg_family, split)
            with _refusing_draws(fn):
                if _takes_dt(fn):
                    g(arg, dt)
                else:
                    g(arg)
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


# What no frame can show, read by a step: a draw from a generator (`random`, `numpy.random`,
# the system's entropy and what is made from it) and a read of the clock (`time`, `datetime`'s
# `now`). The trace refuses a call of one from the author's code or a library's, one handed
# to C code that may call it, and one a `partial` holds (`_c_unshown`). Every other C call is
# read as giving the same value for the same arguments (root I1: an author writing a step
# does not read a changing file or socket in it).
_DRAW_MODULES = frozenset({"random", "_random", "secrets", "uuid", "_uuid"})
_ENTROPY = frozenset({"urandom", "getrandom"})  # `os`'s, from `posix` or `nt`
_CLOCK_READS = frozenset({"now", "utcnow", "today"})  # `datetime`'s classes'


def _python_callable(v) -> bool:
    """A callable whose call runs Python code the call event sees (a function, a method of
    one, a class, an object whose `__call__` is Python, an `lru_cache` of a Python function)."""
    if isinstance(v, (types.FunctionType, type, np.ufunc)):
        return True
    if type(v).__name__ == "_lru_cache_wrapper" and isinstance(getattr(v, "__wrapped__", None), types.FunctionType):
        return True
    if isinstance(v, types.MethodType):
        return isinstance(v.__func__, types.FunctionType)
    return isinstance(getattr(type(v), "__call__", None), types.FunctionType)


def _c_module(v) -> str:
    """The module a C callable is of: its own, its descriptor's class's, its bound object's
    class's, or its own `__module__`."""
    own = getattr(v, "__self__", None)
    if isinstance(own, types.ModuleType):
        return own.__name__
    objclass = getattr(v, "__objclass__", None)
    if objclass is not None:
        return objclass.__module__ or ""
    if isinstance(own, type):
        return own.__module__ or ""
    if own is not None:
        return type(own).__module__ or ""
    return getattr(v, "__module__", None) or type(v).__module__ or ""


def _unshown(v) -> str | None:
    """`v` named as a refusal names it, where calling it draws from a generator or the system's
    entropy, makes or reads a generator, or reads the clock; else None."""
    if not callable(v) or isinstance(v, functools.partial):
        return None
    if isinstance(v, type):  # a generator made: `random.Random(...)`, `numpy.random.PCG64(...)`
        mod = v.__module__ or ""
        return f"{mod}.{v.__name__}" if mod.partition(".")[0] in _DRAW_MODULES or mod.startswith("numpy.random") \
            else None
    if _python_callable(v):
        return None
    got = _drawn(v, None)
    if got is not None:
        return _draw_name(*got)
    mod = _c_module(v)
    top = mod.partition(".")[0]
    name = getattr(v, "__name__", type(v).__name__)
    if (top in _DRAW_MODULES or mod.startswith("numpy.random") or top == "time" and name != "sleep"
            or top in ("posix", "nt", "os") and name in _ENTROPY
            or top in ("datetime", "_datetime") and name in _CLOCK_READS):
        return f"{mod}.{name}"
    return None


def _c_unshown(callee, first) -> str | None:
    """Why a call from the author's code or a library's reaches a draw or the clock: the callee
    (`_unshown`), what a `partial` it calls holds, or its first argument where the callee is C
    code (or a class) that may call it; else None."""
    what = _unshown(callee)
    if what is not None:
        return f"it calls {what}"
    if isinstance(callee, functools.partial):
        for x in (callee.func, *callee.args, *callee.keywords.values()):
            what = _unshown(x)
            if what is not None:
                return f"it calls a partial that holds {what}"
    if _python_callable(callee) and not isinstance(callee, type):
        return None
    what = _unshown(first)
    if what is not None:
        return f"it hands {what} to {getattr(callee, '__name__', type(callee).__name__)}"
    return None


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
            if _author_file(code.co_filename):
                if callee is type and _view_of_trace(first) is not None:
                    frame = sys._getframe(1)
                    _typed(first, f"the type of {object.__getattribute__(first, '__dict__')['_real']!r}",
                           (code.co_filename, frame.f_lineno))
                _refuse_passed_tests(code, callee, first)
            if not _internal(code.co_filename):
                why = _c_unshown(callee, first)
                if why is not None:
                    frame = sys._getframe(1)
                    while frame is not None and not _author_file(frame.f_code.co_filename):
                        frame = frame.f_back
                    site = (frame.f_code.co_filename, frame.f_lineno) if frame is not None else _site_of(fn)
                    raise _inadmissible(3, _updater_name(fn),
                                        f"{why} at {_where(site)}: a draw or a read of the clock, which no frame "
                                        "can show; the trace stops here, before the call")
                return None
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
        raise _inadmissible(3, _updater_name(fn),
                            f"it draws a random value at {_where(site)} ({_draw_name(*got)}), from a generator whose "
                            "state each draw advances; the trace stops here, before the draw")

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
    handles are views there."""
    from palladion.mobject.handle import Mobject

    name = getattr(fn, "__name__", "the updater")
    if not isinstance(fn, types.MethodType):
        return capture.value(fn, name)
    own = fn.__self__
    capture.check(own, "self", _site_of(fn))
    if isinstance(own, Mobject):
        me = arg_family.view(own)
    elif _author_object(own) or type(own) is types.SimpleNamespace:
        me = capture.made[id(own)][1] if id(own) in capture.made else _Stand(own, capture, "self", arg_family)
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
                w.growing, w.through = _components(w)
                w.incremental = any(w.growing)
                if key in writes:  # written both ways: the first parameter's is the one kept (the admission
                    writes[key].path = "both"  # refuses a captured write of any property, clause 1)
                    continue
                writes[key] = w
    return Trace(writes, log)


def _credit(arg_family, cap_family, fn, credits: dict) -> None:
    """After `fn`, one of several updaters traced together, has run: each property written
    so far is credited to its updater. A property two updaters write in one call is
    credited to the first whose write makes it advance from its own old value, else to the
    first that wrote it: the updater a refusal names and whose site it gives."""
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
    return _components(w)[0]


def _components(w: Write) -> tuple:
    """`(growing, through)`: per component of what `w` writes, whether its traced step reads that component's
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
    grows, passed = [], []
    for i in range(n):
        moved = list(base)
        moved[i] += 1.75
        b = at(moved)
        if a is None or b is None:  # not evaluated here: taken as a step from its old value
            grows.append(True)
            passed.append(False)
            continue
        through = a[i] == base[i] and b[i] == moved[i]
        grows.append(abs(a[i] - b[i]) > 1e-9 and not through)
        passed.append(through)
    return tuple(grows), tuple(passed)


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


class _Capture:
    """The captured names of one trace, each rebound to what the trace reads: a handle as
    its view in the trace's family, a container as a copy holding the same, an author's
    function as a copy whose captured names are rebound in turn, an author's object as a
    stand-in that reads its attributes so and keeps what the call sets. What the call
    writes of Python state lands in those copies, where `kept` finds it; an object passed
    through as it is (a module, a class, a library's object) has its attributes compared
    after the call. What the capture meets that holds Python state, changed or not, is
    listed in `mutables` (clause 3 of the admission)."""

    def __init__(self, family):
        self.family = family
        self.made: dict = {}
        self.globals: dict = {}  # id(a function's globals) -> (the copy, {name: what was put there})
        # (place, label, original value, getter of what is there now, what was put, the updater)
        self.places: list = _Places(self)
        self.current = None  # the updater running, whose places these are
        self.held: set = set()  # (id(view), name) of the handles' attributes copied (`view_held`)
        self.checked: set = set()  # (id(view), name) of the handles' attributes checked (`attribute`)
        self.credits: dict = {}  # (id(family), id(node), prop) -> (first writer, first to make it grow) (`_credit`)
        self.mutables: list = []  # (label, what it is, site): Python state the capture met (`_mutable`)
        self.unclassified = None  # (what, site, why): the first read of a handle the trace cannot classify
        self.passed: set = set()  # id of each object passed through as it is whose attributes are compared
        self.callables: dict = {}  # (id(view), name) -> what the trace calls for a handle's callable (`view_callable`)
        # (label, getter of what the script's own binding holds now): read again by value at the emit, where
        # a change the compile's later running of the author's code made shows (`_Updater.sources`)
        self.sources: list = []
        self.arg = None  # the handle the updaters are attached to: the first parameter's
        self.copying: dict = {}  # id of each function whose copy is being made -> `once` at its start (`_function`)
        # edges taken once on the path being copied: a global name of a namespace (`done` in `_copy`)
        # or a container's item (`made` set before its items); a cycle through one ends at its
        # second pass, so `_function` does not count it as a re-entry
        self.once = 0

    def _put(self, place, label: str, original, made, now):
        self.places.append((place, label, original, now, made))
        return made

    def _met(self, v, label: str, site) -> None:
        """Lists `v`, met at `label`, where it holds Python state (`_mutable`)."""
        what = _mutable(v)
        if what is not None:
            fn = self.current
            site = (site() if callable(site) else site) or (_site_of(fn) if fn is not None else None)
            self.mutables.append((label, what, site))

    def _pass(self, v, label: str) -> None:
        """`v`, passed through as it is, has its attributes compared after the call (a
        module's, a class's, a library's object's): one it rebinds is state it keeps."""
        try:
            d = vars(v)
        except TypeError:
            return
        if id(v) in self.passed:
            return
        self.passed.add(id(v))
        lib = isinstance(v, (types.ModuleType, type))  # a library's: an author's module or class is refused
        self.places.append((("vars", id(v)), label, v, lambda d=d, label=label: _by_value(d, label, lib),
                            _by_value(d, label, lib)))
        self.sources.append((label, lambda d=d, label=label: _by_value(d, label, lib)))

    def view_held(self, view, name: str, val, fam):
        """A container or an array the author's code reads from a handle's attribute (`m.history`,
        `self.v`): the trace's copy of it, as a cell's content is (`value`), its places owned by
        the handle; the view holds the copy from then on."""
        d = view.__dict__
        real = d["_real"]
        if (id(view), name) in self.held:
            return val
        self.held.add((id(view), name))
        orig = real.__dict__.get(name, _GONE)
        if orig is not _GONE:
            self.check(orig, name)  # before `_held` copies it and `_holds_handle` walks it
        if orig is _GONE or not _held(orig):  # set by the trace
            return val
        if _holds_handle(orig):  # the view holds its own views of the members
            if not _sdk_attribute(real, name):  # the author's: Python state, as a captured list of handles is
                what = _mutable(orig)
                self.mutables.append((f"{real!r}.{name}", f"{what} holding handles", self.current and
                                      _site_of(self.current)))
            else:  # palladion's own: a change the call makes in the view's copy is state it keeps
                self.places.append((("members", id(val)), name, _members_of(val), lambda val=val: _members_of(val),
                                    _members_of(val)))
            return val
        self._met(orig, f"{real!r}.{name}", None)
        made = self.value(orig, name)
        d[name] = made
        return made

    def view_callable(self, view, name: str, val, site):
        """A callable the author's code reads from a handle's attribute that is not a method of
        palladion's own (`_sdk_method`): what the trace calls in its place, met as a captured
        value is (`value`: its state checked, an author's function copied), an author's method
        of the handle's class with its function copied and bound to the view."""
        key = (id(view), name)
        got = self.callables.get(key)
        if got is None:
            label = f"{view.__dict__['_real']!r}.{name}"
            if isinstance(val, types.MethodType) and val.__self__ is view:
                got = types.MethodType(self.value(val.__func__, label, site), view)
            else:
                got = self.value(val, label, site)
            self.callables[key] = got
        return got

    def view_attribute(self, view, name: str, fam) -> None:
        """An attribute the author's code sets on a view (`m.t += dt`, `self.t`): a place,
        state like a cell's, recorded with what it held before (the handle's, or what the
        trace put there)."""
        d = view.__dict__
        real = d["_real"]
        place = ("hattr", id(real), name)
        if any(x[0] == place for x in self.places):
            return
        self.places.append((place, name, d.get(name, getattr(real, name, _GONE)), lambda: d.get(name, _GONE),
                            d.get(name, _GONE)))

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
        raise _inadmissible(3, _updater_name(fn) if fn is not None else "An updater",
                            f"it holds {label}, {what}{f', at {_where(site)}' if site else ''}, which a step "
                            "would advance; the trace stops here, before anything moves it")

    def attribute(self, view, name: str, val, site) -> None:
        """An attribute of a handle the author's code reads (underscore ones included), at
        its first read in the trace: `val` and the items `value` would walk in it, and the
        handle's own binding, a source read again at the emit (`_refuse_rebound`)."""
        if (id(view), name) in self.checked:
            return
        self.checked.add((id(view), name))
        real = view.__dict__["_real"]
        if name in real.__dict__:  # the handle's own binding: read again at the emit (`_refuse_rebound`)
            self.sources.append((f"{real!r}.{name}", lambda d=real.__dict__, name=name: _binding(d.get(name, _GONE))))
        if self.unclassified is None and not _classified(val):
            self.unclassified = (f"{real!r}.{name}", site, "the handle's own Python value at the compile, not a "
                                 "node's, which no read of a frame follows")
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
        test = next((k for k, x in _VIEW_TESTS.items() if v is x), None)
        if test is not None and self.unclassified is None:  # held under a name of the author's (`_refuse_passed_tests`)
            where = (site() if callable(site) else site) or (_site_of(self.current) if self.current else None)
            self.unclassified = (f"{test} passed as a value ({label})", where, _PASSED_WHY)
        got = self.made.get(id(v))
        if got is not None:
            return got[1]
        self._met(v, label, site)
        if isinstance(v, types.MethodType):
            out = types.MethodType(self.value(v.__func__, label, site), self.value(v.__self__, label, site))
        elif isinstance(v, (types.BuiltinMethodType, types.MethodWrapperType)) and (
                isinstance(v.__self__, _MUTABLE) and _copyable(v.__self__)
                or isinstance(v.__self__, np.ndarray) and v.__self__.dtype != object):
            out = getattr(self.value(v.__self__, label, site), v.__name__)  # bound to the copy of its receiver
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
            self._pass(v, label)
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
            raise _inadmissible(3, _updater_name(self.current) if self.current is not None else "An updater",
                                f"it reaches {name} (defined at {where}), whose closure reaches {name} itself, so "
                                "the trace cannot copy what its closure holds and does not read the state there")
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
            g = space[0]  # a name the call adds to its globals is state it keeps, as one it rebinds
            self.places.append((("names", key), "a global", frozenset(g), lambda g=g: frozenset(g), frozenset(g)))
        g, done = space
        self.once += 1  # a global name is an edge taken once (`_function`), as a container's item
        try:
            for name in _global_names(code):
                if name in g and name not in done:
                    done.add(name)
                    orig = fn.__globals__[name]
                    self.sources.append((name, lambda fg=fn.__globals__, name=name: fg.get(name, _GONE)))
                    at = functools.partial(_named_at, code, name)  # found only for a refusal
                    g[name] = self._put(("global", key, name), name, orig, self.value(orig, name, at),
                                        lambda g=g, name=name: g.get(name, _GONE))
        finally:
            self.once -= 1
        cells = None
        if fn.__closure__:
            cells = []
            for name, c in zip(code.co_freevars, fn.__closure__, strict=True):
                if name == "__class__":  # the class a method's `super()` reads, made by Python: kept as it is
                    cells.append(c)
                    continue
                try:
                    content = c.cell_contents
                except ValueError:  # an empty cell (a name assigned later): as it is, a place the call may set
                    self.mutables.append((name, "a closure variable not yet assigned",
                                          _named_at(code, name)))
                    cells.append(c)
                    continue
                self.sources.append((name, lambda c=c: _contents(c)))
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
        if fn.__dict__:
            self.mutables.append((fn.__name__, "a function carrying attributes", at))
        d = out.__dict__  # an attribute the call sets on its function is state it keeps
        self.places.append((("vars", id(fn)), fn.__name__, fn, lambda d=d, n=fn.__name__: _by_value(d, n),
                            _by_value(d, fn.__name__)))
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
            elif place[0] in ("keys", "set", "len", "names", "members"):
                if got != put:
                    out.append((place, label, original, got, fn))
            elif place[0] == "vars":
                if got != put:
                    name = next((k for k in sorted(map(str, set(got) ^ set(put))) or
                                 [k for k in got if got[k] != put[k]]), "?")
                    out.append((place, f"{label}.{name}", original, got, fn))
            elif got is not put:
                out.append((place, label, original, got, fn))
        return out


_GONE = object()


def _classified(v) -> bool:
    """A value of a handle's attribute whose read the trace classifies: a callable (a method of
    palladion's, whose reads are a node's or a write; any other is met as a captured value,
    `_Capture.view_callable`), an expression (a node's read), a handle or a node (whose reads
    are watched in turn, `_RealReads`), a sequence of handles, or None. Any other (a number, an
    array, a container of values) is the handle's Python state at the compile, which Manim's
    animations may change over time where no read here sees it (clause 4)."""
    from palladion.core.nodes import Node
    from palladion.mobject.handle import Mobject

    if v is None or callable(v) or isinstance(v, (Expr, Mobject, Node)):
        return True
    return isinstance(v, (list, tuple)) and bool(v) and all(isinstance(x, Mobject) for x in v)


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


def _members_of(v) -> tuple:
    """A container of handles as a change the call makes in it shows: its keys and its items by identity."""
    if isinstance(v, MutableMapping):
        return tuple((k, id(x)) for k, x in v.items())
    return tuple(id(x) for x in v)


def _binding(v):
    """A handle's attribute as `_refuse_rebound` reads it again: a handle or a node by identity
    (the node world, read on its own), anything else as it is (read by value)."""
    from palladion.core.nodes import Node
    from palladion.mobject.handle import Mobject

    return ("handle", id(v)) if isinstance(v, (Mobject, Node)) else v


def _sdk_method(v, view) -> bool:
    """A method of palladion's own read from a view: bound to the view or to a class (a
    classmethod), or a staticmethod, its function in palladion's files."""
    if isinstance(v, types.MethodType):
        if not (v.__self__ is view or isinstance(v.__self__, type)):
            return False
        v = v.__func__
    code = getattr(v, "__code__", None)
    return isinstance(v, types.FunctionType) and code is not None and _internal(code.co_filename)


_SDK_ATTRIBUTES: dict = {}


def _sdk_attribute(real, name: str) -> bool:
    """Whether `name` is an attribute palladion's own code sets on handles of `real`'s class: a
    name some method of a palladion class in its MRO stores (`STORE_ATTR`, nested code included).
    Any other set on a handle is the author's."""
    cls = type(real)
    got = _SDK_ATTRIBUTES.get(cls)
    if got is None:
        got = set()
        for k in cls.__mro__:
            module = sys.modules.get(k.__module__)
            if not _internal(getattr(module, "__file__", None) or ""):
                continue
            for v in vars(k).values():
                for f in ((v.fget, v.fset) if isinstance(v, property) else (getattr(v, "__func__", v),)):
                    code = getattr(f, "__code__", None)
                    stack = [code] if code is not None else []
                    while stack:
                        c = stack.pop()
                        got.update(i.argval for i in dis.get_instructions(c) if i.opname == "STORE_ATTR")
                        stack.extend(x for x in c.co_consts if isinstance(x, types.CodeType))
        got = _SDK_ATTRIBUTES[cls] = frozenset(got)
    return name in got


_ATTR_LOADS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()


def _loads_attr(frame, name: str) -> bool:
    """Whether `frame` is at an attribute load of `name` its code writes (not a call that asks
    it from C, as `isinstance` does)."""
    code = frame.f_code
    got = _ATTR_LOADS.get(code)
    if got is None:
        got = _ATTR_LOADS[code] = {i.offset: i.argval for i in dis.get_instructions(code)
                                   if i.opname in ("LOAD_ATTR", "LOAD_METHOD", "LOAD_SUPER_ATTR")}
    return got.get(frame.f_lasti) == name


def _view_of_trace(v):
    """The trace's `_Capture` where `v` is a view of a trace's family, else None."""
    try:
        fam = object.__getattribute__(v, "__dict__").get("_vs")
    except (AttributeError, TypeError):
        return None
    return fam.capture if _Family is not None and isinstance(fam, _Family) else None


# Python's builtins whose answer for a view is the trace's view's, not the object's: its
# class (`type`, `isinstance` asks it from C) and its identity (`id`, `hash`). Called directly
# from the author's code, `type` is watched (`_typed`) and `isinstance` is left as it is; passed
# as a value, C code may call one on views where no call event shows it (`map(type, ms)`).
_VIEW_TESTS = {"type": type, "isinstance": isinstance, "id": id, "hash": hash}
_PASSED_TESTS: weakref.WeakKeyDictionary = weakref.WeakKeyDictionary()
_PASSED_WHY = ("which the code it is handed to may apply to the trace's views, where its answer is the view's class "
               "or identity, not the object's, and no call of it is seen")


def _passed_tests(code) -> tuple:
    """`(name, line)` of each load of one of `_VIEW_TESTS`'s names by `code` that is not the
    callee of a call there: a global load with no NULL pushed for a call, or a name load not
    after a `PUSH_NULL`."""
    got = _PASSED_TESTS.get(code)
    if got is None:
        found, last = [], None
        for i in dis.get_instructions(code):
            if i.argval in _VIEW_TESTS and (i.opname == "LOAD_GLOBAL" and not i.arg & 1 or
                                            i.opname == "LOAD_NAME" and (last is None or last.opname != "PUSH_NULL")):
                found.append((i.argval, i.positions.lineno if i.positions else None))
            last = i
        got = _PASSED_TESTS[code] = tuple(found)
    return got


def _refuse_passed_tests(code, callee, first) -> None:
    """Records, as a read the trace cannot classify (clause 4), one of `_VIEW_TESTS` that the
    author's `code` passes as a value: handed as the first argument to a callable that is not
    the author's Python function (whose own calls are watched), or loaded by `code` other than
    to call it (`_passed_tests`). One held under a name of the author's is met by the capture
    (`_Capture.value`)."""
    caps = getattr(_STEPPING, "traces", ())
    cap = caps[-1] if caps else None
    if cap is None or cap.unclassified is not None:
        return
    fn = callee.__func__ if isinstance(callee, types.MethodType) else callee
    code_of = getattr(fn, "__code__", None)
    seen = isinstance(fn, types.FunctionType) and code_of is not None and _author_file(code_of.co_filename)
    name = None if seen else next((k for k, v in _VIEW_TESTS.items() if first is v), None)
    line = sys._getframe(2).f_lineno if name is not None else None
    if name is None:
        name, line = next(iter(_passed_tests(code)), (None, None))
    if name is not None:
        cap.unclassified = (f"{name} passed as a value", (code.co_filename, line), _PASSED_WHY)


def _typed(view, what: str, site) -> None:
    """A read of a view's own class by the author's code (`type(m)`, `m.__class__`): the class of
    the trace's view of the object, not the object's, so a test of it reads what no frame has
    (clause 4, as an unclassified read)."""
    cap = _view_of_trace(view)
    if cap is not None and cap.unclassified is None:
        real = object.__getattribute__(view, "__dict__")["_real"]
        cap.unclassified = (what, site, f"the class of the trace's view of it ({type(view).__name__}), not "
                                        f"{type(real).__name__}, so a test of it does not read what Manim's does")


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


def _mutable(v) -> str | None:
    """What `v` is, as clause 3 names it, where it holds Python state that a step or the
    script can change between frames, else None: a container, an array that can be written,
    an author's object, a `SimpleNamespace`, an author's class or module (their attributes),
    a weak reference, and any other object a library does not hold as a constant. None for
    numbers, strings, `None`, a handle (the node world: clauses 1 and 4), a function, a
    method or a partial (an author's is copied, and what it captures is met in turn), a
    tuple (its items are met in turn), a library's class or module, and a library's
    constant that is not a container (`_constants`: `RIGHT`, `RED`), or an array that
    cannot be written, and an expression (`Expr`, immutable)."""
    from palladion.mobject.handle import Mobject

    if v is None or v is Ellipsis or isinstance(v, (bool, int, float, complex, str, bytes, Fraction, range, slice,
                                                     np.generic, tuple, Mobject, Expr)):
        return None
    if isinstance(v, frozenset):
        return next((w for w in map(_mutable, v) if w is not None), None)
    if isinstance(v, (types.BuiltinMethodType, types.MethodWrapperType)):  # its receiver is what it holds
        own = v.__self__
        what = None if own is None or isinstance(own, types.ModuleType) else _mutable(own)
        if what is not None:
            return f"the {v.__name__} method of {what}"
    if callable(v) and isinstance(v, (types.FunctionType, types.BuiltinFunctionType, types.MethodType,
                                      functools.partial, np.ufunc, types.MethodDescriptorType,
                                      types.WrapperDescriptorType, types.MethodWrapperType)):
        return None
    if isinstance(v, type):
        return f"the class {v.__name__}, whose attributes are state" if _author_class(v) else None
    if isinstance(v, types.ModuleType):
        file = getattr(v, "__file__", None) or ""
        return f"the module {v.__name__}, whose attributes are state" if file and _author_file(file) else None
    if isinstance(v, np.ndarray) and not v.flags.writeable:
        return None
    if id(v) in _constants():
        return None
    return f"a {type(v).__name__}"


_CONSTANTS: list = [-1, frozenset()]


def _constants() -> frozenset:
    """`id` of each value a module of palladion's or numpy's holds at its top level that is no
    container, a module, a class or a function: a library's constant, read as one (`RIGHT`,
    `RED`). Taken again whenever a module has been loaded since."""
    if _CONSTANTS[0] != len(sys.modules):
        ids = set()
        for name, m in list(sys.modules.items()):
            file = getattr(m, "__file__", None) or ""
            if m is None or not (_internal(file) or name.partition(".")[0] == "numpy"):
                continue
            ids.update(id(x) for x in list(vars(m).values())
                       if not isinstance(x, (types.ModuleType, type, types.FunctionType, MutableMapping,
                                             MutableSequence, MutableSet)))
        _CONSTANTS[:] = [len(sys.modules), frozenset(ids)]
    return _CONSTANTS[1]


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

    def __init__(self, obj, capture: _Capture, label: str, family=None):
        d = object.__getattribute__(self, "__dict__")
        d.update(_obj=obj, _cap=capture, _label=label, _set={}, _family=family)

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
        cap.sources.append((f"{d['_label']}.{name}", lambda obj=obj, name=name: obj.__dict__.get(name, _GONE)))
        fam = d["_family"]
        from palladion.mobject.handle import Mobject

        made = fam.viewed(orig) if fam is not None and isinstance(orig, Mobject) else \
            cap.value(orig, f"{d['_label']}.{name}", _author_site())
        place = ("attr", id(obj), name)
        put = cap._put(place, f"{d['_label']}.{name}", orig, made, lambda name=name: d["_set"].get(name, _GONE))
        d["_set"][name] = put
        return put

    def __setattr__(self, name, value):
        d = object.__getattribute__(self, "__dict__")
        if name not in d["_set"] and name in getattr(d["_obj"], "__dict__", {}):
            getattr(self, name)  # the place, recorded with what it held
        elif name not in d["_set"]:
            place = ("attr", id(d["_obj"]), name)
            d["_cap"].places.append((place, f"{d['_label']}.{name}", _GONE,
                                     lambda name=name: d["_set"].get(name, _GONE), _GONE))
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
    stateful: bool = False  # an updater that writes it is stateful (clause 5): cut to the lists (`_Lists`)
    site: object = None  # where the updater was attached


@dataclass
class _Plan:
    clock: object
    planned: list
    admission: object = None  # `_Admission`: what clause 4 reads again once the clips are written
    refused: Exception | None = None  # a refusal of the plan's, raised once the admission has finished (`emit`)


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


# -- the admission (C3's ruling (a): the allow-list) ---------------------------------------

@dataclass(eq=False)
class _Updater:
    """One updater of the scene as the admission reads it: `h` its carrier, `site` where it is
    attached; `trace` its trace alone on `h`, split (`_read_alone`); `failed` what stopped
    the reading or refused it by clauses 1 to 3, raised in update order (`_admit`)."""

    h: object
    fn: object
    site: tuple
    trace: Trace | None = None
    failed: Exception | None = None
    stateful: bool = False
    unclassified: str | None = None  # the first read the trace cannot classify, as clause 4 states it
    sources: list = field(default_factory=list)  # (label, getter, value after the trace): `_Capture.sources`

    def who(self) -> str:
        return f"{_updater_name(self.fn)}, attached to {self.h!r} at {_where(self.site)}"


@dataclass
class _Admission:
    """The scene's updaters, every one admitted, and `written`, the nodes they write (by id)."""

    updaters: list
    written: dict

    def stateful(self, h, fns: list, w: Write) -> bool:
        """Whether an updater among `fns` on `h` that writes `w`'s property alone is stateful:
        the write is cut to the lists (`_Lists`)."""
        key = (id(w.node), w.prop)
        return any(u.stateful and key in u.trace.writes for u in self.updaters
                   if u.h is h and any(u.fn == f for f in fns))


# Manim 0.20.1's animations that are leaves: every class deriving from `Animation` but not from
# `AnimationGroup` or `ChangeSpeed`, by name, from the pinned release (its class tree, read in
# the pinned environment). An item is a leaf of the walk only where its own class is one of
# palladion's of one of these names, or `AnimationBuilder` (Manim's `.animate`, a
# `_MethodAnimation`); every other class (Manim's groups and wrapper, palladion's own
# animations under other names, an author's subclass) counts as a group, which suspends its
# family whatever its flag (clause 5).
_MANIM_LEAVES = frozenset({
    "Add", "AddTextLetterByLetter", "ApplyComplexFunction", "ApplyFunction", "ApplyMatrix", "ApplyMethod",
    "ApplyPointwiseFunction", "ApplyPointwiseFunctionToCenter", "ApplyWave", "ChangeDecimalToValue",
    "ChangingDecimal", "ClockwiseTransform", "ComplexHomotopy", "CounterclockwiseTransform", "Create",
    "CyclicReplace", "DrawBorderThenFill", "FadeIn", "FadeOut", "FadeToColor", "FadeTransform", "FadeTransformPieces",
    "FocusOn", "GrowArrow", "GrowFromCenter", "GrowFromEdge", "GrowFromPoint", "Homotopy", "Indicate",
    "MaintainPositionRelativeTo", "MoveAlongPath", "MoveToTarget", "PhaseFlow", "RemoveTextLetterByLetter",
    "ReplacementTransform", "Restore", "Rotate", "Rotating", "ScaleInPlace", "ShowIncreasingSubsets", "ShowPartial",
    "ShowPassingFlash", "ShowSubmobjectsOneByOne", "ShrinkToCenter", "SmoothedVectorizedHomotopy",
    "SpinInFromNothing", "SpiralIn", "Swap", "Transform", "TransformAnimations", "TransformFromCopy",
    "TypeWithCursor", "Uncreate", "UntypeWithCursor", "Unwrite", "UpdateFromAlphaFunc", "UpdateFromFunc", "Wait",
    "Wiggle", "Write"})


def _known_leaf(it) -> bool:
    """An item the walk may read as a leaf (`_MANIM_LEAVES`): its own class palladion's, of a
    leaf's name or `AnimationBuilder`."""
    cls = type(it)
    module = sys.modules.get(cls.__module__)
    return (cls.__name__ in _MANIM_LEAVES or cls.__name__ == "AnimationBuilder") and _internal(
        getattr(module, "__file__", None) or "")


def _admit(compiler, handles) -> _Admission | None:
    """The admission: every updater attached in the scene, in Manim's update order, builds
    only where each clause of `CLAUSES` holds; the first that fails one is refused, naming
    the first clause it fails (`Inadmissible`), before any other refusal of an updater. Each
    is first read alone (`_read_alone`: clauses 1 to 3, and its trace), all of them before
    clause 4 is asked, which reads what every updater writes; then, per updater, clauses 4,
    5 and 6 and the hold no read places (`_refuse_unread_hold`). None where no updater is
    attached."""
    from palladion.core import timing as T

    ups = _attached(compiler, handles)
    if not ups:
        return None
    dt = compiler.core.frame / T.FLICKS_PER_SECOND
    tops = _tops(compiler, handles)
    known = _known(compiler, handles)
    with _RealReads.watching():
        for u in ups:
            try:
                _read_alone(u, dt, tops)
            except Exception as e:  # noqa: BLE001  raised in update order, below
                u.failed = e
    written = {id(w.node): w.node for u in ups if u.trace is not None for w in u.trace.writes.values()}
    follows, near = _zone(known, written, clips=False)
    pins = None
    for u in ups:
        if u.failed is not None:
            raise u.failed
        if u.unclassified:
            raise _inadmissible(4, u.who(), u.unclassified)
        _refuse_reads(u, follows, near)
        u.stateful = _takes_dt(u.fn) or _reads_own(u.trace)
        held, unread = _held_by(compiler, u.h)
        if u.stateful and held:
            it = held[0]
            why = "it takes dt" if _takes_dt(u.fn) else "it reads a property it writes"
            raise _inadmissible(5, u.who(), f"it is stateful ({why}), and {_play(it)} at {_where(it.site)} suspends "
                                            f"{u.h!r}'s family")
        if held:
            if pins is None:
                pins = _pinned(_Clock(compiler))
            if pins:
                it, (x, m) = held[0], pins[0]
                raise _inadmissible(6, u.who(), f"{_play(it)} at {_where(it.site)} suspends {u.h!r}'s family, so its "
                                    f"writes may be split around holds, and the timeline carries the {m} of "
                                    f"{_play(x)} at {_where(x.site)}")
        if unread:
            _refuse_unread_hold(u, unread[0])
    return _Admission(ups, written)


def _attached(compiler, handles) -> list:
    """Every updater attached in the scene, as `_Updater`s, in Manim's update order: the
    handles in order, and each one's attachments by call in the script's order, then its
    `AddUpdater` items in the timeline's; an updater attached to one handle twice once."""
    items = [it for it in compiler.items if isinstance(it, _AddUpdater)]
    out = []
    for h in handles:
        mine: list = []
        for fn, site in ([(e.fn, e.site) for e in _events(h) if e.kind == "add"]
                         + [(it.update_function, it.site) for it in items if it.mobject is h]):
            if not any(f == fn for f, _ in mine):  # Manim matches an updater by `==`
                mine.append((fn, site))
        out += [_Updater(h, fn, site) for fn, site in mine]
    return out


def _known(compiler, handles) -> list:
    """Every node the build knows, each once: the scene's tree, the camera's, each tree the
    compile may attach and write (`Compiler.outside`: the trees the timeline names and those
    their values and clips read), and each reached handle's."""
    tops, seen = [], set()
    for n in (compiler.core.root, compiler.s.__dict__.get("_view"), *compiler.outside(),
              *(getattr(h, "node", None) for h in handles)):
        if n is None:
            continue
        while n.parent is not None:
            n = n.parent
        if id(n) not in seen:
            seen.add(id(n))
            tops.append(n)
    return [x for t in tops for x in _subtree(t)]


class _Value:
    """A value read by value, to show a change anywhere inside it: every attribute,
    recursively, through containers, arrays, objects' `__dict__` and `__slots__`, functions'
    closures, defaults and attributes, and what a C object's `__reduce_ex__` gives. Read so: a
    real handle or node the author's code touched (`_RealReads`), a binding the trace read
    (`_refuse_rebound`), a library's constant passed through (`_by_value`). Below the top, a
    node or a handle is read by identity (the node world, read on its own). `uncovered` lists
    each value that cannot be read so (`(where, what)`): a change inside it would not show. An
    expression (`Expr`, whose `__slots__` refuse assignment), a class, a module, a code object,
    a C function and a timeline item (the compile's, which its planning changes as it goes) are
    read by identity. A generator is read by its frame (where it stands, its locals)."""

    _IMMUTABLE = (str, bytes, int, bool, complex, range, slice, type, types.ModuleType, types.CodeType,
                  types.BuiltinFunctionType, types.MethodDescriptorType, types.WrapperDescriptorType,
                  types.MethodWrapperType, types.GetSetDescriptorType, types.MemberDescriptorType, np.dtype,
                  np.ufunc)

    def __init__(self):
        self.uncovered: list = []

    def of(self, top, where: str):
        self.seen: dict = {}
        return self._v(top, where, top=True)

    def _v(self, v, where: str, top: bool = False):
        from palladion.core.nodes import Node
        from palladion.mobject.handle import Mobject
        from palladion.timeline.animation import Animation

        if v is None or v is Ellipsis or v is NotImplemented or isinstance(v, self._IMMUTABLE):
            return v if isinstance(v, (str, bytes, int, bool, complex)) and not isinstance(v, type) else ("i", id(v))
        if isinstance(v, float):
            return "f", v.hex()
        if isinstance(v, (Expr, Animation)):
            return "e", id(v)
        if not top and isinstance(v, (Node, Mobject)):
            return "c", id(v)
        if id(v) in self.seen:
            return "r", self.seen[id(v)]
        self.seen[id(v)] = len(self.seen)
        if isinstance(v, np.ndarray):
            return ("a", v.dtype.str, v.shape, tuple(self._v(x, f"{where}[...]") for x in v.ravel())
                    if v.dtype == object else v.tobytes())
        if isinstance(v, np.generic):
            return "g", v.dtype.str, v.tobytes()
        if isinstance(v, weakref.ref):
            got = v()
            return "w", None if got is None else self._v(got, f"{where}()")
        if isinstance(v, (tuple, list)) and type(v) in (tuple, list):
            return type(v).__name__, tuple(self._v(x, f"{where}[{i}]") for i, x in enumerate(v))
        if type(v) is dict:
            return "d", tuple((self._v(k, f"{where} key"), self._v(x, f"{where}[{k!r}]")) for k, x in v.items())
        if type(v) in (set, frozenset):
            return "s", frozenset(self._v(x, f"{where} member") for x in v)
        if isinstance(v, (types.FunctionType, types.MethodType, functools.partial)):
            if isinstance(v, types.MethodType):
                return "m", self._v(v.__func__, where), self._v(v.__self__, f"{where}.__self__")
            if isinstance(v, functools.partial):
                return "p", self._v(v.func, where), self._v(v.args, where), self._v(v.keywords, where)
            cells = tuple(self._v(_contents(c), f"{where} closure") for c in (v.__closure__ or ()))
            return ("fn", id(v.__code__), self._v(v.__defaults__, where), self._v(v.__kwdefaults__, where), cells,
                    self._v(dict(v.__dict__), f"{where}.__dict__"))
        if isinstance(v, bytearray):
            return "b", bytes(v)
        if isinstance(v, types.GeneratorType):
            f = v.gi_frame
            return "gen", id(v.gi_code), None if f is None else (f.f_lasti, self._v(dict(f.f_locals), where))
        d = getattr(v, "__dict__", None) if not isinstance(v, type) else None
        slots = [n for k in type(v).__mro__ for n in k.__dict__.get("__slots__", ())
                 if n not in ("__dict__", "__weakref__")]
        if isinstance(slots, str):
            slots = [slots]
        base = None
        # a subclass of a builtin container: its items, read by the builtin's own C methods (an
        # override, `__iter__` returning the object itself, never runs), then its attributes
        if isinstance(v, dict):
            base = tuple((self._v(k, where), self._v(x, f"{where}[{k!r}]")) for k, x in dict.items(v))
        elif isinstance(v, (list, tuple)):
            seq = list.__iter__(v) if isinstance(v, list) else tuple.__iter__(v)
            base = tuple(self._v(x, f"{where}[{i}]") for i, x in enumerate(seq))
        elif isinstance(v, (set, frozenset)):
            seq = set.__iter__(v) if isinstance(v, set) else frozenset.__iter__(v)
            base = frozenset(self._v(x, f"{where} member") for x in seq)
        if d is not None or slots or base is not None:
            own = {n: getattr(v, n, _GONE) for n in slots}
            attrs = None if d is None else tuple((k, self._v(x, f"{where}.{k}")) for k, x in list(d.items()))
            return ("o", id(type(v)), base, attrs, tuple((n, self._v(x, f"{where}.{n}")) for n, x in own.items()))
        try:
            red = v.__reduce_ex__(4)
        except Exception:  # noqa: BLE001  nothing reads it by value
            red = None
        if isinstance(red, tuple) and len(red) >= 2:
            return "x", id(type(v)), self._v(red[1:], f"{where} state")
        self.uncovered.append((where, type(v).__name__))
        return "u", id(v)


def _by_value(d: dict, label: str, library: bool = False) -> dict:
    """`d`'s entries by value, the node world by identity (`_Value`): a rebinding and a change
    inside an entry alike show. A module's special names (`__builtins__`, `__warningregistry__`,
    which Python itself changes), and every entry of a library's module or class (`library`),
    whose containers are its caches (`palladion.expr`'s `_INTERN` and `UFUNCS` grow as
    expressions are made), by identity: a rebinding shows, a change inside the entry does not
    (the module docstring's residue)."""
    val = _Value()
    return {k: ("i", id(x)) if library or isinstance(k, str) and k[:2] == k[-2:] == "__"
            else val.of(x, f"{label}.{k}") for k, x in list(d.items())}


def _read_alone(u: _Updater, dt: float, tops: set) -> None:
    """Reads updater `u` alone on its carrier, traced split (its first parameter apart from
    every name it captures, as on Manim's copies), and refuses it by the first of clauses 1
    to 3 it fails. Clause 1: a method bound to a handle or an author's object (a write
    through its self is not told from one through the first parameter), a write through a
    captured name, a write outside the carrier's family or of a tracker that is not the
    carrier, and a change to a real handle or node the author's code touched (`_RealReads`:
    one no view records). Clause 2 is read from the carrier before the trace and named where clause 1
    holds. Clause 3: what the trace stops at (an iterator, a random draw, a schedule verb, a
    closure the trace cannot copy), state the call changes (`_Capture.kept`), and Python state it holds
    (`_Capture.mutables`). Whether it takes dt is read first, as Manim reads
    it: where that raises, the trace cannot run (clause 5)."""
    from palladion.core import Tracker
    from palladion.mobject.handle import Mobject

    h, fn, who = u.h, u.fn, u.who()
    node = getattr(h, "node", None)
    c2 = (f"{h!r} has no node, so the steps, which are a node's, have no node to stand on" if node is None else
          None if _top(node) in tops else f"{h!r} is on no tree the compile writes")

    reads = _RealReads()

    def changed():
        got = reads.changed()
        if got is None:
            return None
        what, unread = got
        if unread is not None:
            return _inadmissible(1, who, f"it touches {what} on the object itself, which holds {unread[1]} at "
                                         f"{unread[0]}, a value no comparison reads, so a change would not show")
        return _inadmissible(1, who, f"it changes {what} on the object itself, through a name the trace does not "
                                     "rebind, so no view records the change")

    own = getattr(fn, "__self__", None) if isinstance(fn, types.MethodType) else None
    if own is not None and (isinstance(own, Mobject) or _author_object(own) or type(own) is types.SimpleNamespace):
        raise _inadmissible(1, who, f"it is a method bound to {own!r}, and a write through its self is not told "
                                    "from one through its first parameter")
    try:
        _takes_dt(fn)
    except (TypeError, ValueError) as e:
        if c2 is not None:
            raise _inadmissible(2, who, c2) from None
        raise _inadmissible(5, who, f"whether it takes dt cannot be read: inspect.signature raises {e!r}, as "
                                    "Manim's own call does") from None
    try:
        with reads.current():
            run = _run([fn], h, dt, True)
    except Exception as e:
        got = changed()
        if got is not None and got.clause < getattr(e, "clause", 4):
            raise got from None
        if c2 is not None and getattr(e, "clause", 3) > 2:
            raise _inadmissible(2, who, c2) from None
        name = f"{_updater_name(fn)} is not admitted"
        if isinstance(e, Inadmissible) and e.args[0].startswith(name):  # named where it is attached
            e.args = (f"{who} is not admitted" + e.args[0][len(name):], *e.args[1:])
        raise
    got = changed()
    if got is not None and got.clause == 1:
        raise got
    t = u.trace = _reached(_traced(*run), run)
    if run[2].unclassified:  # the author's code met a handle's own value, or a node, through a view first
        what, site, why = run[2].unclassified
        u.unclassified = f"it reads {what}{f' at {_where(site)}' if site else ''}, {why}"
    elif reads.got:
        what, name, site = reads.got
        u.unclassified = (f"it reads {what}.{name}{f' at {_where(site)}' if site else ''} on the object itself, "
                          "not through a view the trace made, so the read is its value at the compile, not the "
                          "frame's")
    family = {id(n) for x in h.get_family() if getattr(x, "node", None) is not None for n in _subtree(x.node)}
    for w in t.writes.values():
        what = f"{_node_name(w.node)}'s {w.prop} (at {_lines(w.lines)})"
        if w.path != "argument":
            raise _inadmissible(1, who, f"it writes {what} through a captured name, not its first parameter")
        if id(w.node) not in family:
            raise _inadmissible(1, who, f"it writes {what}, outside {h!r}'s family")
        if isinstance(w.node, Tracker) and w.node is not node:
            raise _inadmissible(1, who, f"it writes {what}, a tracker that is not its carrier")
    if c2 is not None:
        raise _inadmissible(2, who, c2)
    if got is not None:
        raise got
    capture = run[2]
    kept = capture.kept()
    if kept:
        raise _inadmissible(3, who, f"it changes {kept[0][1]} from call to call, state kept in Python")
    if capture.mutables:
        label, what, site = capture.mutables[0]
        raise _inadmissible(3, who, f"it holds {label}, {what}{f', at {_where(site)}' if site else ''}, Python "
                                    "state that a step or the script can change between frames")
    u.sources = [(label, get, _Value().of(get(), label)) for label, get in capture.sources]


# palladion's own files that make and read the trace's views: their touches of a real handle
# are the views' own (`_RealReads`)
_VIEW_FILES = tuple(f"{_PKG}{p}" for p in ("mobject/animate.py", "animation/updaters.py"))


_WATCH: list = [None]  # the current trace's `_RealReads`, while its call runs


class _RealReads:
    """The watch over one trace of the real handles and nodes, the objects behind the views:
    every touch of a real handle (an attribute read, set or deleted on a handle that is not one
    of the trace's views) that the author's code or a library's makes, itself or through
    palladion's code it called (the nearest frame that is the views' own, `_VIEW_FILES`, or not
    palladion's decides), and every touch of a node by the author's code or a library's itself.
    Such an object is one the capture did not rebind (a handle in a frozenset, a named tuple, a
    library's module) or the engine's node: a read there is its value at the compile, not the
    frame's (clause 4), and a write there is one no view records (clause 1). `got` keeps the
    first touch (what, which attribute, the author's line nearest it); `touched` each object
    touched, by value as it stood before its first touch (a handle with the nodes of its
    family), which `changed` compares after the call. The hooks (`watching`: `__getattribute__`,
    `__setattr__` and `__delattr__` on `Mobject` and `Node`) are put on once for the whole
    admission, each trace's watch made current (`_WATCH`) for its call, on its thread."""

    def __init__(self):
        self.got = None
        self.thread = threading.get_ident()
        self.touched: dict = {}  # id -> (object, its name, its value before the first touch)
        self.busy = False

    @staticmethod
    @contextlib.contextmanager
    def watching():
        from palladion.core.nodes import Node
        from palladion.mobject.handle import Mobject

        plain = object.__getattribute__
        kinds: dict = {}  # code -> 0 palladion's, 1 the views' own, 2 the author's or a library's

        def kind(code) -> int:
            got = kinds.get(code)
            if got is None:
                file = code.co_filename
                got = kinds[code] = 1 if file.startswith(_VIEW_FILES) else 0 if _internal(file) else 2
            return got

        def handle_touched(me, obj, name, f) -> bool:
            if me.busy or name == "__class__" or threading.get_ident() != me.thread or "_real" in plain(obj,
                                                                                                         "__dict__"):
                return False
            k = kind(f.f_code)
            if name == "__dict__" and k != 2:
                return False
            while k == 0:  # the nearest frame that decides: the views' own, or the author's or a library's
                f = f.f_back
                if f is None:
                    return False
                k = kind(f.f_code)
            return k == 2

        def node_touched(me, obj, name, f) -> bool:
            return (not me.busy and name != "__class__" and threading.get_ident() == me.thread
                    and kind(f.f_code) == 2)

        def watch(touched):
            def on_get(obj, name):
                me = _WATCH[0]
                if me is not None:
                    f = sys._getframe(1)
                    if touched(me, obj, name, f):
                        me._keep(obj, name, f)
                return plain(obj, name)

            def on_set(obj, name, value):
                me = _WATCH[0]
                if me is not None:
                    f = sys._getframe(1)
                    if touched(me, obj, name, f):
                        me._keep(obj, name, f)
                object.__setattr__(obj, name, value)

            def on_del(obj, name):
                me = _WATCH[0]
                if me is not None:
                    f = sys._getframe(1)
                    if touched(me, obj, name, f):
                        me._keep(obj, name, f)
                object.__delattr__(obj, name)
            return on_get, on_set, on_del

        hooks = {Mobject: watch(handle_touched), Node: watch(node_touched)}
        names = ("__getattribute__", "__setattr__", "__delattr__")
        saved = [(c, n, c.__dict__.get(n)) for c in hooks for n in names]
        for c, fns in hooks.items():
            for n, fn in zip(names, fns, strict=True):
                setattr(c, n, fn)
        try:
            yield
        finally:
            for c, n, was in saved:
                if was is None:
                    delattr(c, n)
                else:
                    setattr(c, n, was)

    @contextlib.contextmanager
    def current(self):
        """This watch, current for the call it wraps."""
        outer, _WATCH[0] = _WATCH[0], self
        try:
            yield self
        finally:
            _WATCH[0] = outer


    def _value(self, obj) -> tuple:
        """`obj` by value (`_Value`), a handle with the nodes of its family."""
        from palladion.core.nodes import Node

        val = _Value()
        node = None if isinstance(obj, Node) else obj.__dict__.get("node")
        nodes = _subtree(node) if node is not None else []
        return val.of(obj, "it"), tuple(val.of(n, _node_name(n)) for n in nodes), tuple(val.uncovered)

    def _keep(self, obj, name, f):
        from palladion.core.nodes import Node

        self.busy = True  # what follows touches `obj` again, unwatched
        try:
            what = type(obj).__name__
            try:
                what = _node_name(obj) if isinstance(obj, Node) else type(obj).__name__ + (
                    f"[{obj.__dict__['node'].key!r}]" if getattr(obj.__dict__.get("node"), "key", None) else "")
            except Exception:  # noqa: BLE001  named by its type alone
                pass
            if id(obj) not in self.touched:
                self.touched[id(obj)] = (obj, what, self._value(obj))
            if self.got is None:
                while f is not None and not _author_file(f.f_code.co_filename):
                    f = f.f_back
                self.got = (what, name, (f.f_code.co_filename, f.f_lineno) if f is not None else None)
        finally:
            self.busy = False

    def changed(self) -> tuple | None:
        """The first object touched that holds a value the comparison cannot read (so a change
        would not show) or whose value the call changed: its name and the value unread
        (`(where, type)`, None where it changed); else None."""
        for obj, what, was in self.touched.values():
            if was[2]:
                return what, was[2][0]
            if self._value(obj) != was:
                return what, None
        return None


def _zone(known: list, written: dict, *, clips: bool) -> tuple:
    """`(follows, near)` for clause 4, each `id(node)` -> why, as a clause: `follows`, every
    node an updater writes (`written`) and, closed over the bindings, every node whose
    authored values (and, with `clips`, its clips) read a node of `near`; `near`, those and
    every ancestor and descendant of one (a box holds what is below it, a place moves with
    what is above it)."""
    from palladion.timeline.presence import _read_targets, _stated_exprs

    nodes = {id(n): n for n in known}
    nodes.update(written)
    reads = {}
    for n in nodes.values():
        exprs = list(_stated_exprs(n))
        if clips:
            for c in n.clips():
                for v in (c.start, c.end, c.expr, c.rate, c.spring):
                    exprs.extend(x for x in (v if isinstance(v, tuple) else (v,)) if isinstance(x, Expr))
        got = {id(r.node): r.node for r in _read_targets(exprs) if getattr(r, "node", None) is not None}
        if got:
            reads[id(n)] = got
    follows = {i: "an updater writes it" for i in written}
    while True:
        near = dict(follows)
        for i in list(follows):
            n = nodes[i]
            for x in _subtree(n)[1:]:
                near.setdefault(id(x), f"it is drawn below {_node_name(n)}, whose place moves as {follows[i]}")
            p = n.parent
            while p is not None:
                near.setdefault(id(p), f"its box holds {_node_name(n)}, and {follows[i]}")
                p = p.parent
        grew = False
        for i, got in reads.items():
            hit = next((r for j, r in got.items() if j in near and j != i), None)
            if i not in follows and hit is not None:
                follows[i] = f"its value reads {_node_name(hit)}, where {near[id(hit)]}"
                grew = True
        if not grew:
            return follows, near


def _refuse_reads(u: _Updater, follows: dict, near: dict) -> None:
    """Clause 4 (strict): every read of `u`'s steps is of a constant, of its own family, or of
    a node outside `near` (`_zone`); a read of its own family's box or place is a read of the
    carrier's ancestors too, which `follows` must not hold."""
    h = u.h
    family = {id(n) for x in h.get_family() if getattr(x, "node", None) is not None for n in _subtree(x.node)}
    above = []
    p = h.node.parent
    while p is not None:
        above.append(p)
        p = p.parent
    for w in u.trace.writes.values():
        for node, channel, prop in _reads(w):
            what = f"{_node_name(node)}'s {prop if channel == 'property' else channel}"
            if id(node) in family:
                hit = next((a for a in above if id(a) in follows), None) if channel != "property" else None
                if hit is not None:
                    raise _inadmissible(4, u.who(), f"it reads {what}, which moves with {_node_name(hit)}, and "
                                                    f"{follows[id(hit)]}")
            elif id(node) in near:
                raise _inadmissible(4, u.who(), f"it reads {what}, and {near[id(node)]}")


def _refuse_clip_reads(compiler, handles, admission) -> None:
    """Clause 4 read again once the animations' clips are written (`emit`), each clip's
    expressions a binding as an authored value is: an animation whose clip reads a node an
    updater writes makes its own node follow that one."""
    if admission is None:
        return
    follows, near = _zone(_known(compiler, handles), admission.written, clips=True)
    for u in admission.updaters:
        _refuse_reads(u, follows, near)


def _refuse_rebound(admission) -> None:
    """Clause 3 read again at the emit, the last point of the compile that runs the author's
    code (the leaves' emit, between the trace and here): each binding the trace read (a
    global, a closure's cell, an author's object's attribute, what an object passed through
    holds; `_Capture.sources`), by value, the node world by identity, as the trace left it.
    One the compile's running of the author's code changed since would leave the step baked
    from what it no longer holds. The script itself cannot rebind one between plays: the
    timeline is whole before the compile, and no Python runs once the scene is built."""
    if admission is None:
        return
    for u in admission.updaters:
        for label, get, was in u.sources:
            if _Value().of(get(), label) != was:
                raise _inadmissible(3, u.who(), f"{label} changed between the trace and the emit (the compile ran the "
                                                "author's code between them), so the steps baked from it would not "
                                                "be what it holds")


class _Unproved(Exception):
    pass


def _reads_own(t: Trace, only: Write | None = None) -> bool:
    """Clause 5's second test, of an updater's trace alone (or of a handle's updaters traced
    together, `_admit_together`; `only` one write of it): whether a step reads a property the
    updater writes, other than a write's own previous value passed through unchanged or
    cancelled exactly. A read of a node it writes, or of an ancestor or a descendant of one,
    by its box or its place (which move with what it writes), counts as one, but a
    translation's read of its own node's box and place, which move with it alone where the
    updater writes no rotation, scale or angle of the node. A cancellation is exact only
    through sums, negation and scaling by a power of two: one through other scaling (`x * 0.1
    * 10 - x`) rounds the previous value back in, and any other operation over a read that
    cancelled (`ceil`, `min`, a condition) does not prove it gone."""
    from palladion.core.nodes import Components, StepState
    from palladion.expr import param
    from palladion.ir.schema_fb import ExprOp as Op

    keys = {(id(w.node), w.node._prop(w.prop).pid) for w in t.writes.values()}
    near = set()
    for w in t.writes.values():
        near |= {id(x) for x in _subtree(w.node)}
        p = w.node.parent
        while p is not None:
            near.add(id(p))
            p = p.parent
    for w in t.writes.values():
        if only is not None and w is not only:
            continue
        prop = w.node._prop(w.prop)
        n = prop.components
        turned = {(id(w.node), w.node._prop(q).pid) for q in ("rotation", "scale", "angle")} & keys
        out = w.step(StepState(Components(tuple(param(1 + j) for j in range(n))), param(n + 2), param(n + 1),
                               param(0)))
        memo: dict = {}

        def own(r):  # the component of w's previous value a read of w.node stands for, else None
            if r.channel == "property" and r.property == prop.pid:
                return r.component, False
            if w.prop == "translation" and not turned and r.channel in ("anchor_box", "points_box"):
                return r.component % 3, True
            if w.prop == "translation" and not turned and r.channel == "world" and 12 <= r.component < 15:
                return r.component - 12, True
            return None

        def exact(k) -> bool:
            return k != 0 and abs(np.frexp(k)[0]) == 0.5

        def merge(a, b, k):
            c = dict(a)
            for i, x in b.items():
                c[i] = c.get(i, 0.0) + k * x
            return {i: x for i, x in c.items() if x != 0.0}

        def lin(e):  # (coefficient of each previous component, anything else added, a previous value met, inexact)
            got = memo.get(id(e))
            if got is not None:
                return got
            op, args = e.op, e.args
            if op == Op.Const:
                got = ({}, e.value != 0, False, False)
            elif op == Op.Param:
                got = ({e.index - 1: 1.0}, False, True, False) if 1 <= e.index <= n else ({}, True, False, False)
            elif op == Op.Read:
                r = e.owner
                node = getattr(r, "node", None)
                at = own(r) if node is w.node else None
                if at is not None:
                    got = ({at[0]: 1.0}, at[1], True, False)
                elif node is not None and ((r.channel == "property" and (id(node), r.property) in keys)
                                           or (r.channel != "property" and id(node) in near)):
                    raise _Unproved
                else:
                    got = ({}, True, False, False)
            elif not args:
                got = ({}, True, False, False)
            else:
                parts = [lin(x) for x in args if isinstance(x, Expr)]
                met = any(p[2] for p in parts)
                inexact = any(p[3] for p in parts)
                if op in (Op.Add, Op.Sub) and len(args) == 2:
                    (ca, ra, _, _), (cb, rb, _, _) = parts
                    c = merge(ca, cb, 1.0 if op == Op.Add else -1.0)
                    if inexact and (set(ca) | set(cb)) - set(c):  # cancelled through inexact scaling
                        raise _Unproved
                    got = (c, ra or rb, met, inexact)
                elif op == Op.Neg:
                    c, r, m, i = parts[0]
                    got = ({j: -x for j, x in c.items()}, r, m, i)
                elif op in (Op.Mul, Op.Div) and len(args) == 2:
                    (ca, ra, ma, ia), (cb, rb, mb, ib) = parts
                    a, b = args
                    if not ma and not mb:
                        got = ({}, ra and (rb or op == Op.Div), False, False)
                    elif not mb and b.op == Op.Const and (op == Op.Mul or b.value != 0):
                        k = b.value if op == Op.Mul else 1.0 / b.value
                        got = ({j: k * x for j, x in ca.items() if k * x != 0.0}, ra and b.value != 0, True,
                               ia or not exact(b.value))
                    elif op == Op.Mul and not ma and a.op == Op.Const:
                        got = ({j: a.value * x for j, x in cb.items() if a.value * x != 0.0}, rb and a.value != 0,
                               True, ib or not exact(a.value))
                    else:
                        raise _Unproved
                elif met:
                    raise _Unproved
                else:
                    got = ({}, True, False, False)
            memo[id(e)] = got
            return got

        try:
            for i, e in enumerate(out):
                if not isinstance(e, Expr):
                    continue
                c, rest, _, _ = lin(e)
                if c and not (c == {i: 1.0} and not rest):
                    return True
        except _Unproved:
            return True
    return False


def _held_by(compiler, h) -> tuple:
    """`(holders, unread)`: every item of the scene that suspends a node of `h`'s family, by
    V3's read (`suspenders`) or the structural walk (`_walked`), no window and no length;
    and those the walk finds that no item V3's read names covers: the item, one around it,
    or one inside it that the tree proves to start and end with it (a shorter one leaves the
    rest of the item's hold unread)."""
    nodes = [x.node for x in h.get_family() if getattr(x, "node", None) is not None]
    read = list({id(s): s for n in nodes for s, _ in suspenders(compiler, n)}.values())
    walk = _walked(compiler)
    walked = list({id(it): it for n in nodes for x in _subtree(n) for it in walk.get(id(x), ())}.values())
    covered = {id(s) for s in read} | {id(x) for s in read for x in _inside(s)}
    clock = None

    def spans(s, it) -> bool:  # an item read inside `it` covers it only over its whole span
        nonlocal clock
        clock = clock or _Clock(compiler)
        return all(clock.same(_Pt(s, k), _Pt(it, k)) for k in ("start", "end"))

    unread = [it for it in walked if id(it) not in covered
              and not any(id(x) in covered and spans(x, it) for x in _inside(it))]
    return list({id(x): x for x in read + walked}.values()), unread


def _inside(it) -> list:
    """Every item inside `it`, at any depth (a group's members, a wrapper's held animation)."""
    out, stack = [], [*getattr(it, "animations", ()), *getattr(it, "items", ())]
    while stack:
        x = stack.pop()
        out.append(x)
        stack += [*getattr(x, "animations", ()), *getattr(x, "items", ())]
    return out


def _walked(compiler) -> dict:
    """`id(node)` -> every item that may suspend it, by a walk of the timeline's structure
    wider than V3's read: a known leaf (`_known_leaf`) suspends what it animates and what its
    `group=` names, with what those draw, unless it is written not to suspend
    (`suspend_mobject_updating=False`); anything else counts as a group (a stand-in and a
    wrapper included), which suspends that and what every item inside it animates or names,
    whatever its flag and theirs (ChangeSpeed rebuilds its group with the default flag;
    `TransformMatchingShapes` is Manim's group). A `Sequential` or a `Parallel` is the
    timeline's, which Manim plays as plays, not as a group."""
    from palladion.timeline.animation import Animation

    got = compiler.__dict__.get("_updater_walk")
    if got is not None:
        return got
    got = {}
    wrappers = list(compiler.__dict__.get("_wrappers", ()))
    stood = {id(x) for x in (*wrappers, *getattr(compiler, "stood", {}).values())}

    def named(it, own: bool) -> list:  # `own`: its subjects too (a group's are its members', walked as theirs)
        out = []
        if own:
            try:
                out = list(it.subjects())
            except Exception:  # noqa: BLE001  a subject the compile itself refuses later: nothing to name here
                out = []
        g = getattr(it, "group", None)
        if g is not None and hasattr(g, "family_nodes"):
            out += g.family_nodes()
        return out

    for it in (*compiler.items, *wrappers):
        if not isinstance(it, Animation) or isinstance(it, _UpdaterItem):
            continue
        grouped = id(it) in stood or not _known_leaf(it)
        if not grouped and not getattr(it, "suspend_mobject_updating", True):
            continue
        inside = [x for x in _inside(it) if not isinstance(x, _UpdaterItem)]
        tops = named(it, not inside) + [n for x in inside for n in named(x, not _inside(x))] if grouped else \
            named(it, True)
        for top in tops:
            for n in _subtree(top):
                got.setdefault(id(n), []).append(it)
    compiler.__dict__["_updater_walk"] = got
    return got


def _refuse_unread_hold(u: _Updater, it) -> None:
    """Clause 5's second part: a hold of the carrier's family that the structural walk finds
    and the scene's lifecycle read (V3's) does not cover (`_held_by`) refuses every write on
    that carrier, stateful or not: the emitter splits a write around the holds the read
    places, so it would step through this one. It goes once V3's read covers the walk."""
    raise _inadmissible(5, u.who(), f"{_play(it)} at {_where(it.site)} names {u.h!r} inside a group or a wrapper, "
                                    f"where the scene's lifecycle read does not say whether or over what span it "
                                    f"holds {u.h!r}'s updaters, so a write split around the holds the read places "
                                    "would step through this one")


def plan(compiler, handles) -> None:
    """The plan phase, which the compile asks through `Mobject._plan_updaters(compiler,
    handles)` after its items' `_plan` and before it writes the animations' clips: the
    admission first (`_admit`, which refuses the first updater not admitted), then each
    handle's updaters traced over each span, each write classed by the animations on its
    object, what this head does not build refused, and what is stepped (`stepped`) and what
    a live play leaves to the updater (`live`) declared to the compile. `handles` are the
    scene's reached handles, in Manim's update order. A refusal here waits for `emit`, so that
    clause 4's second read, over the animations' clips, comes before it; the declarations
    made before it are taken back."""
    _PLANS.pop(compiler, None)
    items = [it for it in compiler.items if isinstance(it, _UpdaterItem)]
    if not items and not any(h.__dict__.get(_LOG) for h in handles):
        return
    admission = _admit(compiler, handles)
    declared = {k: set(compiler.__dict__[k]) for k in ("_stepped", "_live") if k in compiler.__dict__}
    try:
        out = _plan(compiler, handles, items, admission)
    except (UpdaterRefused, WaitsForV3) as e:
        for k in ("_stepped", "_live"):
            if k in declared:
                compiler.__dict__[k] = declared[k]
            else:
                compiler.__dict__.pop(k, None)
        out = _Plan(None, [], admission, e)
    _PLANS[compiler] = out


def _plan(compiler, handles, items: list, admission) -> _Plan:
    from palladion.core import timing as T

    if compiler.frame_clock == "manim":
        _refuse_frame_clock(compiler, items, handles)
    clock = _Clock(compiler)
    for it in items:
        _placed(clock, it)
    timed = _timed(clock, handles)
    dt = compiler.core.frame / T.FLICKS_PER_SECOND
    out = _Plan(clock, [], admission)
    segmented = [(h, *_segments(compiler, clock, h, timed[id(h)])) for h in handles if timed.get(id(h))]
    together = _admit_together(compiler, clock, segmented, admission, dt)
    ranks: dict = {}
    lists_of: dict = {}
    for h, segments, windows in segmented:
        if segments:
            _refuse_blocked(h, handles, windows)
        lists = lists_of[id(h)] = _Lists(compiler, clock, h, windows)
        for seg_start, seg_end, entries in segments:
            ranks.setdefault(id(h), len(ranks))
            _plan_segment(compiler, clock, h, ranks[id(h)], seg_start, seg_end, entries, dt, lists, out.planned,
                          admission, together[(id(h), tuple(id(e[1]) for e in entries))])
    _refuse_seeded(clock, out.planned, lists_of)
    return out


def _constant(w: Write) -> bool:
    """Whether stateless write `w` gives the same value whenever it is made: it advances no
    component and reads nothing, but, for a translation, its own node's box or place, which a
    placement (`set_x`, `move_to`) reads to set itself outright."""
    return not w.incremental and all(n is w.node and w.prop == "translation" and ch != "property"
                                     for n, ch, _ in _reads(w))


def _refuse_seeded(clock: _Clock, planned: list, lists_of: dict) -> None:
    """Clause 5: a stateful write, cut to the lists, starts from the values in force where it
    starts. One written earlier by a write emitted while its object is not proved on the lists
    (a stateless write is emitted over its whole window) is not Manim's, which calls no updater
    of an object off the lists: refused where the stateful write reads it or writes it (a read
    of a node's box or place counts every write of the node, of one below it or of one above
    it). A constant write (`_constant`) gives the same value whenever it is made, so one whose
    object is on over some of that span, where Manim makes it too, seeds nothing."""
    for pw in planned:
        if not pw.stateful:
            continue
        w = pw.write
        reads = _reads(w)
        props = {(id(n), p) for n, ch, p in reads if ch == "property"} | {(id(w.node), w.prop)}
        near: set = set()
        for n, ch, _ in reads:
            if ch != "property":
                near |= {id(x) for x in _subtree(n)}
                while n is not None:
                    near.add(id(n))
                    n = n.parent
        for q in planned:
            x = q.write
            if q is pw or not ((id(x.node), x.prop) in props or id(x.node) in near) or clock.le(pw.start, q.start):
                continue
            end = q.end if clock.le(q.end, pw.start) else pw.start
            lists = lists_of[id(q.h)]
            if lists.on_over(q.start, end) or _constant(x) and lists.meets(q.start, end):
                continue  # covered, or a constant write Manim makes too while its object is on in that span
            raise _inadmissible(5, f"{_who(w, pw.fns)}, attached to {pw.h!r} at {_where(pw.site)}",
                                f"it is stateful, and its write of {_node_name(w.node)}'s {w.prop} (at "
                                f"{_lines(w.lines)}) reads {_node_name(x.node)}'s {x.prop}, which {_who(x, q.fns)} "
                                f"writes (at {_lines(x.lines)}) from {_point_text(q.start)} while {q.h!r} is not "
                                f"proved on the scene's lists, where Manim calls none of {q.h!r}'s updaters")


@dataclass
class _Together:
    """One segment's updaters of a handle traced together, as they are emitted
    (`_admit_together`): `plain` the first parameter the object itself, `split` apart from the
    names they capture; `stateful` the keys of the writes that read what they write together."""

    plain: Trace
    split: Trace
    stateful: frozenset


def _admit_together(compiler, clock: _Clock, segmented: list, admission, dt: float) -> dict:
    """Clauses 1 and 5 read over each segment's updaters of a handle together, as the plan
    emits them (`(id(handle), ids of the updaters)` -> `_Together`), for every segment of the
    scene before the plan refuses anything else. Clause 1: the trace the plan emits (the first
    parameter the object itself) does what the admitted trace did (apart from the captured
    names): the two traces do not part (`_parted`; under a live play `_plan_segment` refuses
    that, with its remedy), and it writes nothing no admitted trace writes; its unclassified reads
    and its state are refused as clauses 4 and 3 refuse them. Clause 5: where the updaters
    together read a property they write (`_reads_own`), they are stateful, so none of their
    family's suspenders may stand in the scene."""
    out: dict = {}
    for h, segments, _ in segmented:
        for s0, s1, entries in segments:
            fns = [e[1] for e in entries]
            key = (id(h), tuple(map(id, fns)))
            if key in out:
                continue

            def who(fn, entries=entries):
                site = next((e[2] for e in entries if e[1] is fn), entries[0][2])
                return f"{_updater_name(fn)}, attached to {h!r} at {_where(site)}"

            plain = _emitted(fns, h, dt, False, who)
            split = _emitted(fns, h, dt, True, who)
            live = any(_kind(compiler, it, h.node) == "live" for it, iv in suspenders(compiler, h.node)
                       if not clock.disjoint(it, iv, s0, s1))
            parted = _parted(plain, split)
            if parted is not None and not live:  # under a live play `_plan_segment` refuses it, with its remedy
                at, fn = parted
                raise _inadmissible(1, who(fn or fns[0]), f"it does not do the same with {h!r} itself as its first "
                                    "parameter, as it runs outside a play, as with its first parameter apart from "
                                    f"the names it captures, as it was admitted: the two traces part at {at}")
            if parted is None:
                mine = [u for u in admission.updaters if u.h is h and any(u.fn == f for f in fns)]
                for k, w in plain.writes.items():
                    if not any(k in u.trace.writes for u in mine):
                        raise _inadmissible(1, who(w.origin or fns[0]), f"it writes {_node_name(w.node)}'s {w.prop} "
                                            f"(at {_lines(w.lines)}) traced with {h!r}'s other updaters in force "
                                            "with it, which it does not write traced alone, as it was admitted")
            stateful = frozenset(k for k, w in plain.writes.items() if len(fns) > 1 and _reads_own(plain, w))
            if stateful:
                held = _held_by(compiler, h)[0]
                if held:
                    w = plain.writes[next(iter(stateful))]
                    fn = w.origin or fns[0]
                    it = held[0]
                    others = _and([_updater_name(f) for f in fns if f is not fn])
                    raise _inadmissible(5, who(fn), f"traced with {others}, in force with it on {h!r} as Manim runs "
                                        f"them together, it is stateful (together they read "
                                        f"{_node_name(w.node)}'s {w.prop}, which they write), and {_play(it)} at "
                                        f"{_where(it.site)} suspends {h!r}'s family")
            out[key] = _Together(plain, split, stateful)
    return out


def _emitted(fns, h, dt: float, split: bool, who) -> Trace:
    """`fns` traced together on `h` as the plan emits them (`trace`), what the admission
    refuses in a trace alone refused here too: state kept or held in Python (clause 3, `kept`
    and `mutables`) and a read the trace cannot classify (clause 4), each naming the updater by
    `who`."""
    run = _run(fns, h, dt, split)
    capture = run[2]
    kept = capture.kept()
    if kept:
        raise _inadmissible(3, who(kept[0][4] or fns[0]),
                            f"it changes {kept[0][1]} from call to call, state kept in Python")
    if capture.mutables:
        label, what, site = capture.mutables[0]
        raise _inadmissible(3, who(next((f for f in fns if site and _site_of(f) == site), fns[0])),
                            f"it holds {label}, {what}{f', at {_where(site)}' if site else ''}, Python state that a "
                            "step or the script can change between frames")
    if capture.unclassified:
        what, site, why = capture.unclassified
        fn = max((f for f in fns if site and (_site_of(f) or ("", 0))[0] == site[0] and _site_of(f)[1] <= site[1]),
                 key=lambda f: _site_of(f)[1], default=fns[0])
        raise _inadmissible(4, who(fn), f"it reads {what}{f' at {_where(site)}' if site else ''}, {why}")
    return _reached(_traced(*run), run)


def _refuse_blocked(h, handles, windows: list) -> None:
    """Manim's `Mobject.update` returns at an object whose own updating is suspended, before it
    reaches its members: an updater of `h` under an ancestor left suspended by a call on the
    ancestor alone (`suspend_updating(recursive=False)`) is never called there, where this build
    would run it."""
    for x in handles:
        if x is h or not any(m is h for m in x.get_family()):
            continue
        last = next((e for e in reversed(_events(x)) if e.kind in ("suspend", "resume")), None)
        if last is not None and last.kind == "suspend":
            _, fn, *_, site, _ = windows[0]
            raise UpdaterRefused(
                f"{_updater_name(fn)}, attached to {h!r} at {_where(site)}, is under {x!r}, whose own updating the "
                f"suspend_updating at {_where(last.site)} leaves suspended: Manim's update of {x!r} returns before "
                f"it reaches {h!r}, so Manim does not call {_updater_name(fn)}, and this build would.")


def emit(compiler, handles) -> None:
    """The emit phase, which the compile asks through `Mobject._emit_updaters(compiler,
    handles)` once the animations' clips are written: clause 4 read again with the clips
    (`_refuse_clip_reads`), the plan's refusal if it made one, then each planned write split
    around the spans over which Manim's suspension holds its object (`suspension_spans`),
    each piece checked against the animations that write the same property
    (`compiler.writers`), and the step clips written, one `Updater` per handle in update
    order."""
    from palladion.core import Updater

    planned = _PLANS.pop(compiler, None)
    if planned is None:
        return
    _refuse_clip_reads(compiler, handles, planned.admission)
    _refuse_rebound(planned.admission)
    if planned.refused is not None:
        raise planned.refused
    clock = planned.clock
    pieces: dict = {}  # (id(node), prop) -> [_Piece]
    drawn = _drawn_elsewhere(compiler)
    written = {(id(pw.write.node), pw.write.prop) for pw in planned.planned}
    for pw in planned.planned:
        w = pw.write
        upd = _who(w, pw.fns)
        gaps = _gaps(compiler, clock, pw)
        _refuse_unplaced_hold(compiler, clock, pw, gaps, upd)
        runs = _runs(pw.start, pw.end, gaps, clock.le)
        if runs.unordered is not None:
            _refuse_unordered(pw, upd, *runs.unordered)
        ivs = runs.pieces
        _check_drawn(compiler, clock, pw, ivs, gaps, upd, drawn, written)
        for a, b in ivs:
            _check_writers(compiler, clock, pw, w, a, b, gaps, upd, ivs)
            pieces.setdefault((id(w.node), w.prop), []).append(_Piece(w, a, b, pw.rank, pw.fns, pw.h))
    updaters = {}
    for (_, prop), ps in pieces.items():
        for group in _composed(clock, ps):
            _refuse_stale(group)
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


def _plan_segment(compiler, clock: _Clock, h, rank: int, s0: _Pt, s1: _Pt, entries: list, dt: float,
                  lists: _Lists, out: list, admission, together: _Together) -> None:
    """Traces `h`'s updaters in force over [s0, s1), cuts each stateful write to the lists
    (`_Lists`), classes it by the animations that suspend `h` there (this module's docstring),
    declares it to the compile and adds it to `out`. Every updater here is admitted: each
    write goes through the first parameter to `h`'s own family (clause 1), and a stateful one
    is under no suspender of that family (clause 5)."""
    fns = [fn for _, fn, _ in entries]
    plain = together.plain
    sus = [(it, iv) for it, iv in suspenders(compiler, h.node) if not clock.disjoint(it, iv, s0, s1)]
    for it, _ in sus:
        if _is_transform(it):
            fn = _writer_of(fns, h, dt)
            _refuse_transform(it, h, _updater_name(fn), next(e[2] for e in entries if e[1] is fn), fn)
    live = [(it, iv) for it, iv in sus if _kind(compiler, it, h.node) == "live"]
    frozen = [(it, iv) for it, iv in sus if _kind(compiler, it, h.node) == "frozen"]
    t = plain
    if live:
        t = together.split
        under = live[0][0]
        parted = _parted(plain, t)
        if parted is not None:
            parted, fn = parted
            raise UpdaterRefused(
                f"{_updater_name(fn or fns[0])} does not do the same when its first parameter is {h!r} and when it "
                f"is a copy of it, as it is for each copy {_play(under)} at {_where(under.site)} makes while it "
                f"plays on {h!r}: the two traces part at {parted}. Write the updater to do the same with a copy of "
                f"{h!r} as its first parameter as with {h!r} itself.")
    animated = {id(it): {id(n) for n in suspended(compiler, it)} for it, _ in live}
    for w in t.writes.values():
        fn = w.origin if w.origin is not None else fns[0]
        site = next((e[2] for e in entries if e[1] is fn), entries[0][2])
        alone = admission.stateful(h, fns, w)
        stateful = alone or (id(w.node), w.prop) in together.stateful
        if stateful and not alone:
            _refuse_partly_together(clock, lists, h, w, entries, s0, s1)
        p0, p1 = s0, s1
        if stateful or _replaced_before(compiler, clock, h, s1):
            got = lists.cut(fn, s0, s1)
            if got is None:
                continue
            p0, p1 = got
        else:
            _refuse_stranded(lists, w, fn, site, s0, s1)
        _refuse_after_replacement(compiler, clock, h, p0, fn, site)
        # the path rule (this module's docstring), per live play: through the argument, the play's
        # copy where the node is in its animated family (live) and a clone whose changes are dropped
        # elsewhere (split around the play)
        through, dropped = [], []
        for it, iv in live:
            (through if id(w.node) in animated[id(it)] else dropped).append((it, iv))
        if _follows(w.node, w.prop):
            _refuse_followed(w, _updater_name(fn), site)
        _declare_stepped(compiler, w.node, w.prop)
        if not w.incremental:  # an increment Manim adds to the play's: refused
            for it, _ in through:
                _refuse_passed(it, w, fn, site)
                _declare_live(compiler, it, w.node, w.prop)
        out.append(_Planned(w, h, p0, p1, rank, fns, list(frozen), dropped, live, stateful, site))
    for it, _ in live:  # the carrier's updaters run through live copies: no write of theirs stops there
        _declare_live(compiler, it, h.node, None)


def _refuse_partly_together(clock: _Clock, lists: _Lists, h, w: Write, entries: list, s0: _Pt, s1: _Pt) -> None:
    """Clause 5: a write the handle's updaters make stateful together (each stateless alone) is
    traced only where they are in force together over the whole of each one's attachment window:
    one that runs alone before or after the segment writes, while its object may be off the
    lists, the values the recurrence starts from, or carries it across the segment's edge."""
    for _, f, site in entries:
        win = next((x for x in lists.windows if x[1] is f and clock.le(x[2], s0) and clock.le(s1, x[3])), None)
        if win is not None and clock.same(win[2], s0) and clock.same(win[3], s1):
            continue
        others = _and([_updater_name(e[1]) for e in entries if e[1] is not f])
        span = "" if win is None else f" ({_point_text(win[2])} to {_point_text(win[3])})"
        raise _inadmissible(5, f"{_updater_name(f)}, attached to {h!r} at {_where(site)}",
                            f"traced with {others}, in force with it on {h!r} as Manim runs them together, it is "
                            f"stateful (together they read {_node_name(w.node)}'s {w.prop}, which they write), and "
                            f"they are in force together over part of its attachment only: from {_point_text(s0)} to "
                            f"{_point_text(s1)}, of its attachment{span}")


_AXES = "xyz"


def _component_names(w: Write, ks) -> str:
    named = w.node._prop(w.prop).components == 3 and w.prop in ("translation", "scale")
    return _and([_AXES[k] if named else str(k) for k in sorted(ks)])


def _refuse_passed(item, w: Write, fn, site) -> None:
    """Under live copies the play's own change of a property the updater sets through its
    argument is dropped whole (`_declare_live`), where Manim's copies carry the play's change
    of every component the updater passes through (`set_x` leaves y and z to the play):
    refused where the play changes a component the write passes through."""
    passed = {k for k, t in enumerate(w.through) if t}
    if not passed:
        return
    moved = _play_moves(item, w.node, w.prop)
    hit = passed if moved is None else passed & moved
    if hit:
        raise UpdaterRefused(
            f"{_updater_name(fn)}, attached to {w.handle!r} at {_where(site)}, sets {_node_name(w.node)}'s {w.prop} "
            f"through its first parameter (at {_lines(w.lines)}) and passes its {_component_names(w, hit)} through "
            f"unchanged, which {_play(item)} at {_where(item.site)} changes while it plays: Manim's copies carry "
            f"that change under the updater, and this build drops the play's change of {w.prop} where the updater "
            "writes it.")


def _play_moves(item, node, prop):
    """The components of `node.prop` that `item`'s own changes move at some progress (each
    evaluated at a value of the property and three progresses, every other leaf held), or
    None where that cannot be read (taken as all)."""
    from palladion.expr import const, param, replace_leaves
    from palladion.ir.schema_fb import ExprOp as Op
    from palladion.ir.schema_fb import ExprType as Type

    try:
        changes = [c for c in item.changes() if c.node is node and c.prop == prop]
    except Exception:  # noqa: BLE001  unread: every component taken as moved
        return None
    n = node._prop(prop).components
    base = [0.25 + 0.5 * j for j in range(n)]

    def leaf(e):
        if e.op == Op.Const:
            return None
        if e.type == Type.Bool:
            return const(False)
        if e.op == Op.Param and 1 <= e.index <= n:
            return const(base[e.index - 1])
        return const(0.375 + 0.0625 * (e.index % 7))

    moved: set = set()
    for c in changes:
        for p in (0.25, 0.5, 1.0):
            try:
                out = c.value(const(p), tuple(param(1 + j) for j in range(n)))
                got = [float(x) for x in replace_leaves(tuple(out), leaf)]
            except Exception:  # noqa: BLE001  not evaluated here: every component taken as moved
                return None
            moved |= {k for k in range(n) if abs(got[k] - base[k]) > 1e-12}
    return moved


def _refuse_stranded(lists, w: Write, fn, site, s0: _Pt, s1: _Pt) -> None:
    """A stateless write is emitted over its whole window, while its object is off the lists
    too (`_Lists`); its last write stays in force after the window. Refused where the window
    ends while its object is off and the object may come on after it: Manim calls no updater
    of an object off the lists, so its value there is not the window's last write."""
    got = lists.stranded(fn, s0, s1)
    if got is None:
        return
    end, after = got
    h = lists.h
    shows = f"comes on at {_edge_text(after.on)}" if isinstance(after, Span) else \
        f"may come on after it, past where the scene-list model stops ({after.fact})"
    raise UpdaterRefused(
        f"{_updater_name(fn)}, attached to {h!r} at {_where(site)}, writes {_node_name(w.node)}'s {w.prop} up to "
        f"{_point_text(end)}, where it is taken off, and {h!r} is off the scene's lists when it is taken off and "
        f"{shows} with that write in force: Manim calls {_updater_name(fn)} only while {h!r} is on, so the value "
        "there is not that write.")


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


def _follows(node, prop: str) -> bool:
    v = node.stored(prop)
    return any(isinstance(c, Expr) for c in (v if isinstance(v, (tuple, list)) else (v,)))


def _kind(compiler, item, node) -> str:
    """How `item` suspends `node`: "frozen" for an animation group (not a `Succession`),
    which suspends its members' objects before any member copies them, unless every member
    that holds `node` introduces it and no `group=` is given (Manim leaves an introducer's
    object out of the group it suspends); "live" otherwise, the copies running the updaters.
    Which members hold `node` is V3's suspended family of each (`_holds`), so a member that is
    itself a group with `group=` counts. Read for a stateless write's split: a stateful one
    is under no suspender (clause 5)."""
    from palladion.timeline.composition import AnimationGroup, Succession

    if isinstance(item, AnimationGroup) and not isinstance(item, Succession):
        if item.group is None:
            holding = [a for a in item.animations if _holds(compiler, a, node)]
            if holding and all(getattr(a, "introducer", False) for a in holding):
                return "live"
        return "frozen"
    return "live"


def _holds(compiler, anim, node) -> bool:
    """Whether `node` is in what `anim` suspends: V3's suspended family of it (`Compiler.frozen`
    and what those draw), not its own objects alone, so an inner group's `group=` counts."""
    return any(n is node for n in suspended(compiler, anim))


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
    `b` (the tree's, `_Clock.le`). Only a stateless write reaches it with gaps (a stateful
    updater under a suspender is refused by the admission, clause 5). A gap proved outside the
    segment is left out; the rest are put in order of their starts and swept once, a gap that starts no later than where the write is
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


def _point_text(pt: _Pt) -> str:
    """A point of the timeline as the author wrote it."""
    if pt.item is None:
        return f"the scene's {pt.which}"
    site = getattr(pt.item, "site", None)
    return f"the {pt.which} of {_play(pt.item)}" + (f" at {_where(site)}" if site is not None else "")


def _refuse_unordered(pw: _Planned, upd: str, p: _Pt, q: _Pt) -> None:
    """A stateless write whose pieces around the holds (`_runs`) need an order the tree does
    not prove: refused with its facts, never built on a guess and never handed to the timing
    solve as a backwards piece."""
    w = pw.write
    raise UpdaterRefused(
        f"{upd}, attached to {pw.h!r} at {_where(pw.site)}, writes {w.handle!r}'s {w.prop} around the holds of "
        f"{pw.h!r}'s updaters, and this build cannot order {_point_text(p)} against {_point_text(q)}: it cannot "
        "tell where the updater runs between them.")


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
    `TransformFromCopy`'s target read during its play by a stateful write (clause 5's test),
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
        if live:  # a live play suspends the carrier: a stateful write is refused under it (clause 5)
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


def _pinned(clock: _Clock) -> list:
    """Every `.at` and `.until` on the scene's timeline, as `(item, ".at" | ".until")`, an item
    and its stand-in once."""
    from palladion.timeline.animation import played

    got = clock.__dict__.get("_pinned")
    if got is None:
        got, seen, stack = [], set(), [clock.root]
        while stack:
            x = stack.pop(0)
            for y in (x, played(x)):
                if id(y) not in seen:
                    seen.add(id(y))
                    got += [(y, m) for m, v in ((".at", getattr(y, "_at", None)),
                                                (".until", getattr(y, "_until", None))) if v is not None]
            stack[:0] = list(clock._children(played(x)))
        clock.__dict__["_pinned"] = got
    return got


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


def _refuse_stale(group: list) -> None:
    """Pieces of one property from several handles are one step clip (`_composed`), each step
    given the one before's value, while a read in a step is taken at the previous frame: a
    later piece that reads the property, or the box or place of the written node or of one
    above or below it, which an earlier piece moves in the same frame, would read it stale
    (`set_x` lowers through the node's box). Refused."""
    for i in range(1, len(group)):
        q = group[i]
        for node, channel, prop in _reads(q.write):
            for p in group[:i]:
                w = p.write
                near = {id(x) for x in _subtree(w.node)}
                up = w.node.parent
                while up is not None:
                    near.add(id(up))
                    up = up.parent
                if node is w.node and channel == "property" and prop == w.prop or (
                        channel != "property" and id(node) in near):
                    what = prop if channel == "property" else channel.replace("_", " ")
                    raise UpdaterRefused(
                        f"{_who(q.write, q.fns)} (on {q.h!r}) reads {_node_name(node)}'s {what} (at "
                        f"{_lines(q.write.lines)}), which {_who(w, p.fns)} (on {p.h!r}) changes in the same "
                        f"frame before it: the two write {_node_name(w.node)}'s {w.prop} as one step, in which that "
                        "read is taken at the previous frame.")


def _who(w: Write, fns: list) -> str:
    """The updater whose write `w` is, among `fns` traced together, by name."""
    return _updater_name(w.origin if w.origin is not None else fns[0])


def _writer_of(fns: list, h, dt: float):
    """The first of `fns` that writes `h`'s family: the updater a refusal of what steps `h`
    names."""
    if len(fns) == 1:
        return fns[0]
    family = {id(n) for x in h.get_family() if x.node is not None for n in _subtree(x.node)}
    t = trace(fns, h, dt=dt)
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

__all__ = ["CLAUSES", "ITEMS", "LATER_ITEMS", "WAITING", "Inadmissible", "Trace", "UpdaterRefused", "WaitsForV3",
           "Write", "add_updater",
           "clear_updaters", "emit", "plan", "remove_updater", "resume_updating", "suspend_updating",
           "suspenders", "suspension_spans", "trace", *ITEMS.values()]
