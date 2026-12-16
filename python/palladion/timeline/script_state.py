"""The play form's script state: where each object stands at the script's line, as Manim's
script reads it (C3 V3; root `I1` as narrowed for build-time `play`, AD15's play-form rule).

`s.play(...)` appends to the timeline in script order, and a plain read written after a play
answers the state the plays before it leave, as Manim's does. The timeline still animates
every handle from its base (the state before the first play), so the base is never changed:
the state at the script's line is kept apart, as a *shadow*, a copy (`copy_placed`) of the
outermost owner of each object a play touches, with its family, on which each play's end
state is replayed as Manim reaches it. The shadows are the builder's alone: never on the
scene's tree, never on the wire.

A read answers from the shadows (`answer`, which `plain_reads` asks for every read it wraps,
outside a compile, the hand-over and a view): a touched object from its own shadow; an
untouched one whose family holds touched objects (a group made after the plays) from a copy
made for that read, over fresh copies of the shadows it holds, so nothing of the shadows
changes. Refused by name (`PLAY_READ_UNKNOWN`), with the form that reads the engine's state:
a read of an object whose end state the play that touched it is not ported for here, and a
read of an object an updater moves (it moves every frame, so no line of the script knows
where it stands), once a play has run with it on the scene.

The end states (`_apply`), each Manim's at the end of its play:

- `.animate` chains: their recorded calls, replayed on the shadow (Manim's target, built from
  the subject's state at the line), where the rate function ends at 1; at 0, nothing.
- `Recorded` animations (a `Transform` to a target Manim builds with the subject's methods:
  `Rotate`, `Rotating`, `ScaleInPlace`, `FadeToColor`, `Indicate`, the growers, ...): the
  same rule on their recorded methods; `FadeIn` and `FadeOut` leave their subject as it was
  (FadeOut's clean-up interpolates it back to its start).
- `MoveAlongPath`: moved to the path's point at the rate function's end.
- `ReplacementTransform` and its kin: the source wears the target's state (Manim's source is
  left with the target's points and style), the target is unchanged; a read of a member of
  the source is refused, naming the target's.
- `TransformFromCopy`, `FadeTransform`, `FadeTransformPieces` (whose clean-up restores the
  source), the introducers that end at their subject, the indications, `Wait`, `Add`, `Do`
  and the updater items: nothing.
- Groups through their members in Manim's order; a wrapper as the animation it holds.
- Anything else: its subjects' end states are unknown, and a read of them is refused.
"""

from __future__ import annotations

import weakref

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError

CODE = "PLAY_READ_UNKNOWN"
_TOL = 1e-12


def current():
    """The script state that answers reads now, or None (`plain_reads.HOOK`)."""
    from palladion.mobject import plain_reads

    return plain_reads.HOOK[0]


class _Unknown:
    """Why a handle's state at the script's line is not known: the item that left it so."""

    __slots__ = ("item", "why")

    def __init__(self, item, why: str):
        self.item, self.why = item, why


class ScriptState:
    """One play-form scene's shadows (the module's docstring)."""

    def __init__(self, scene):
        self._scene = weakref.ref(scene)
        self.memo: dict = {}  # copy_placed's memo: id(real handle or node) -> its shadow
        self.pinned: list = []  # every real a shadow or a mark names, alive as long as the state
        self.unknown: dict[int, _Unknown] = {}  # id(real) -> why its state is not known
        self.updated: dict[int, int] = {}  # id(real) -> the play an `AddUpdater` attached it at
        self.plays = 0  # the plays applied
        self._frozen: list[dict] = []  # parallel scopes: id(real) -> its shadow as the scope began
        self._answers: dict[int, tuple] = {}  # id(handle) -> (weakref, version, what a read of it answers)

    # -- the shadows ---------------------------------------------------------------------
    def shadowed(self, h) -> bool:
        return id(h) in self.memo and _is_handle(self.memo[id(h)])

    def touch(self, h):
        """`h`'s shadow, made with its outermost owner's (and that owner's family) the first time."""
        got = self.memo.get(id(h))
        if got is not None and _is_handle(got):
            return got
        from palladion.mobject.copying import _NODES_FIRST, _handles, copy_placed

        from palladion.mobject.plain_reads import Off

        top = _top(h)
        with Off():  # a copy reads what the objects hold, never the script's state
            self.memo.pop(_NODES_FIRST, None)  # each new top copies its node subtrees first (`copy_placed`)
            copy_placed(top, self.memo)
            self.pinned.extend(_handles(top))
            got = self.memo.get(id(h))
            if got is None:  # not reached from its owner (a part an owner holds beside its members)
                self.memo.pop(_NODES_FIRST, None)
                copy_placed(h, self.memo)
                self.pinned.extend(_handles(h))
                got = self.memo[id(h)]
        return got

    def state(self, h):
        """What `h` reads as at the script's line inside a port: the innermost parallel scope's
        snapshot of it, else its shadow, else itself (`h` is untouched)."""
        for scope in reversed(self._frozen):
            got = scope.get(id(h))
            if got is not None:
                return got
        got = self.memo.get(id(h))
        return got if got is not None and _is_handle(got) else h

    def mapped(self, v):
        """An argument of a replayed method, each handle as `state` reads it."""
        from palladion.mobject.handle import Mobject

        if isinstance(v, Mobject):
            return self.state(v)
        if isinstance(v, list):
            return [self.mapped(x) for x in v]
        if isinstance(v, tuple) and any(isinstance(x, Mobject) for x in v):
            return tuple(self.mapped(x) for x in v)
        return v

    def _freeze(self, h) -> None:
        """Before a port inside a parallel scope edits `h`'s shadow: the scope's snapshot of
        that shadow's top, so the scope's other ports read it as the scope began."""
        if not self._frozen:
            return
        scope = self._frozen[-1]
        if id(h) in scope:
            return
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import Off

        top = _top(h)
        self.touch(top)  # the shadow first: the snapshot is of the state the scope began with
        fresh: dict = {}
        with Off():
            copy_placed(self.memo[id(top)], fresh)
        for real in reachable([top]):
            s = self.memo.get(id(real))
            if s is not None and id(s) in fresh:
                scope[id(real)] = fresh[id(s)]

    def mark_unknown(self, h, item, why: str) -> None:
        """`h`'s family, and every owner above it, end the play in a state not known here."""
        from palladion.mobject.membership import reachable

        mark = _Unknown(item, why)
        for real in reachable([h]) + _owners_above(h):
            self.unknown.setdefault(id(real), mark)
            self.pinned.append(real)

    # -- a play ------------------------------------------------------------------------
    def played(self, item) -> None:
        """Replays `item`'s end state on the shadows, as Manim's play of it leaves its subjects."""
        self.plays += 1
        self._apply(item, parallel=False)

    def _apply(self, item, *, parallel: bool) -> None:
        from palladion.animation import add as _add, do as _do, updaters as _updaters
        from palladion.animation.creation import (Create, DrawBorderThenFill, ShowIncreasingSubsets, ShowPartial,
                                                  SpiralIn, Uncreate, Unwrite)
        from palladion.animation.fading import _Fade
        from palladion.animation.indication import (Blink, Circumscribe, Flash, FocusOn,
                                                    ShowPassingFlashWithThinningStrokeWidth, Wiggle)
        from palladion.animation.specialized import Broadcast
        from palladion.animation.movement import MoveAlongPath
        from palladion.animation.homotopies import ApplyWave
        from palladion.animation.recorded import Recorded
        from palladion.animation.rotation import _Turn
        from palladion.animation.speedmodifier import ChangeSpeed
        from palladion.mobject.animate import AnimationBuilder
        from palladion.morph.fade import FadeTransform
        from palladion.morph.kin import TransformFromCopy
        from palladion.morph.transform import ReplacementTransform

        from .animation import Hold, Parallel, Sequential, Wait
        from .composition import AnimationGroup, Succession

        if isinstance(item, Sequential):
            for it in item.items:
                self._apply(it, parallel=False)
            return
        if isinstance(item, Parallel):
            self._scope(item.items)
            return
        if isinstance(item, (Flash, Circumscribe, Broadcast, Blink, ShowPassingFlashWithThinningStrokeWidth)):
            return  # Manim draws its own shapes, or ends its subject where it began
        if isinstance(item, AnimationGroup):
            if isinstance(item, Succession) or (item.lag_ratio >= 1 and len(item.animations) > 1):
                for a in item.animations:
                    self._apply(a, parallel=False)
            else:
                self._scope(item.animations)
            return
        if isinstance(item, ChangeSpeed):
            self._apply(item.anim, parallel=parallel)
            return
        if isinstance(item, (Wait, Hold, _add.Add, _do.Do, TransformFromCopy, FadeTransform, _Fade, FocusOn,
                             Wiggle, ApplyWave)):
            return
        if isinstance(item, _updaters._UpdaterItem):
            if isinstance(item, _updaters._AddUpdater):
                from palladion.mobject.membership import reachable

                for real in reachable(list(item.mobjects)):
                    self.updated.setdefault(id(real), self.plays)
                    self.pinned.append(real)
            return
        if isinstance(item, (Uncreate, Unwrite)):
            self._unknown(item, "leaves its subject with none of its path drawn")
            return
        if isinstance(item, (Create, DrawBorderThenFill, ShowIncreasingSubsets, SpiralIn, ShowPartial)):
            return  # its subject drawn whole at the end, as it was
        if isinstance(item, AnimationBuilder):
            self._ported(item, lambda work: self._replay(item, work))
            return
        if isinstance(item, _Turn):
            self._ported(item, lambda work: work.rotate(item.angle, item.axis, about_point=self.mapped(item.about_point),
                                                        about_edge=item._edge))
            return
        if isinstance(item, Recorded):
            self._ported(item, lambda work: item._record(_Arguments(self, work)))
            return
        if isinstance(item, MoveAlongPath):
            def move(work, r):
                path = self.state(item.path)
                work.move_to(path.point_from_proportion(r))

            self._ported(item, move, fraction=True)
            return
        if isinstance(item, ReplacementTransform):
            self._replaced(item)
            return
        self._unknown(item, "is not followed at the script's line yet")

    def _scope(self, items) -> None:
        """Ports that start together: each reads the others' subjects as the scope began."""
        if len(items) <= 1:
            for it in items:
                self._apply(it, parallel=False)
            return
        self._frozen.append({})
        try:
            for it in items:
                self._apply(it, parallel=True)
        finally:
            self._frozen.pop()

    @staticmethod
    def _end(item) -> float | None:
        """Where the item's rate function leaves its progress at the end: Manim's
        `interpolate(1)` (its argument reversed under `reverse_rate_function`)."""
        try:
            r = item.rate_func(0.0 if getattr(item, "reverse_rate_function", False) else 1.0)
            return float(r)
        except (TypeError, ValueError, ArithmeticError):
            return None

    def _ported(self, item, edit, *, fraction: bool = False) -> None:
        """Replays `edit` on the shadow of `item`'s subject where the item ends at its target
        (rate 1), nothing where it ends where it began (rate 0); a fractional end (a
        `Recorded` that turns `backwards` counts its own), unknown, except where `fraction`
        says the edit takes the fraction itself."""
        from palladion.animation.recorded import Recorded

        r = self._end(item)
        if isinstance(item, Recorded) and r is not None and item.backwards:
            r = 1.0 - r
        if r is None:
            self._unknown(item, "ends on a rate function that gives no number at its end")
            return
        if not fraction and abs(r) <= _TOL:
            return
        if not fraction and abs(r - 1.0) > _TOL:
            self._unknown(item, f"ends partway to its target (its rate function gives {r:g} at the end)")
            return
        subject = item.mobjects[0]
        self._freeze(subject)
        work = self.touch(subject)
        try:
            edit(work, r) if fraction else edit(work)
        except Exception as e:  # noqa: BLE001 - a port that cannot replay: the state is not known here
            self._unknown(item, f"could not be followed at the script's line ({type(e).__name__}: {e})")

    def _replay(self, builder, work) -> None:
        for name, args, kwargs in builder._calls:
            getattr(work, name)(*[self.mapped(a) for a in args], **{k: self.mapped(v) for k, v in kwargs.items()})

    def _replaced(self, item) -> None:
        """Manim's source is left wearing the target's state: its shadow is a copy of the
        target as it stands; its members are no longer known (Manim's are aligned to the
        target's family)."""
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable

        r = self._end(item)
        if r is None or abs(r - 1.0) > _TOL:
            if r is not None and abs(r) <= _TOL:
                return
            self._unknown(item, "ends partway to its target")
            return
        source, target = item.mobjects[0], item.target_mobject
        if any(id(x) in self.unknown for x in reachable([target])):
            self._unknown(item, "takes a target whose state is not known here")
            return
        from palladion.mobject.plain_reads import Off

        self._freeze(source)
        with Off():
            worn = copy_placed(self.state(target), {})
        mark = _Unknown(item, f"leaves {source!r} wearing {target!r}'s points, whose members and owners are not as "
                              f"they were: read {target!r}")
        for real in reachable([source])[1:] + _owners_above(source):
            self.unknown.setdefault(id(real), mark)
            self.pinned.append(real)
        self.memo[id(source)] = worn
        self.pinned.append(source)

    def _unknown(self, item, why: str) -> None:
        for h in getattr(item, "mobjects", ()) or ():
            self.mark_unknown(h, item, why)

    # -- a read ------------------------------------------------------------------------
    def answer(self, h, name: str, *, inside_edit: bool = False):
        """The handle a read of `h` reads from at the script's line: its shadow, a copy made
        for this read over the shadows its family holds, or None (`h` itself). Raises
        `PLAY_READ_UNKNOWN` where the state is not known here. None where this state's scene
        is gone (a scene that played and was dropped answers no other scene's reads).
        `inside_edit` (a read the package makes): where `h`'s members cannot be walked as they
        stand, an edit of them is under way (a number's `set_value` reads its own style while
        its old parts give way to new ones), and `h` reads itself: an edit of a handle a play
        took is refused before it starts, so such a handle's state is its base."""
        if not self.plays or self._scene() is None:
            return None
        for scope in reversed(self._frozen):  # a port inside a parallel scope: as the scope began
            got = scope.get(id(h))
            if got is not None:
                return got
        from palladion.mobject.handle import MEMBERSHIP
        from palladion.mobject.membership import reachable

        # What a read of `h` answers changes only with a play (its marks and shadows) or a
        # change of some family's members: kept per handle until then (a shadow's own reads,
        # inside a replay, are the many).
        version = (self.plays, MEMBERSHIP[0])
        kept = self._answers.get(id(h))
        if kept is not None and kept[0]() is h and kept[1] == version:
            if kept[2] == "self":
                return None
            if kept[2] == "shadow":
                return self.memo[id(h)]
        try:
            family = reachable([h])
        except ValueError:
            if inside_edit:
                return None
            raise
        above = _owners_above(h)
        for x in family + above:
            mark = self.unknown.get(id(x))
            if mark is not None:
                _refuse_unknown(h, name, x, mark)
            got = self.updated.get(id(x))
            if got is not None and self.plays > got:
                _refuse_updated(h, name, x, None)
            event = _carries_updater(x)
            if event is not None:
                _refuse_updated(h, name, x, event)
        got = self.memo.get(id(h))
        if got is not None and _is_handle(got):
            self._keep(h, version, "shadow")
            return got
        if not any(self.shadowed(x) for x in family):
            self._keep(h, version, "self")
            return None
        return self._made_for_read(h, family)

    def _keep(self, h, version, decision: str) -> None:
        try:
            self._answers[id(h)] = (weakref.ref(h), version, decision)
        except TypeError:  # a handle no weak reference reaches: asked again each read
            pass

    def _made_for_read(self, h, family):
        """A copy of the untouched `h` whose touched members are fresh copies of their
        shadows (the shadows themselves stay as they are)."""
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable

        from palladion.mobject.plain_reads import Off

        pre: dict = {}
        done: set[int] = set()
        for x in family:
            if id(x) in done or not self.shadowed(x):
                continue
            fresh: dict = {}
            with Off():
                copy_placed(self.memo[id(x)], fresh)
            for real in reachable([x]):
                done.add(id(real))
                s = self.memo.get(id(real))
                if s is not None and id(s) in fresh:
                    pre[id(real)] = fresh[id(s)]
                    node, snode = getattr(real, "node", None), getattr(s, "node", None)
                    if node is not None and snode is not None and id(snode) in fresh:
                        pre[id(node)] = fresh[id(snode)]
        with Off():
            return copy_placed(h, pre)


class _Arguments:
    """The shadow a `Recorded` animation's `_record` edits, its arguments' handles read at the
    script's line: the methods it calls run on the shadow."""

    __slots__ = ("_state", "_work")

    def __init__(self, state: ScriptState, work):
        object.__setattr__(self, "_state", state)
        object.__setattr__(self, "_work", work)

    def __getattr__(self, name: str):
        attr = getattr(object.__getattribute__(self, "_work"), name)
        if not callable(attr):
            return attr
        state = object.__getattribute__(self, "_state")

        def call(*args, **kwargs):
            attr(*[state.mapped(a) for a in args], **{k: state.mapped(v) for k, v in kwargs.items()})
            return self

        return call


def _is_handle(v) -> bool:
    from palladion.mobject.handle import Mobject

    return isinstance(v, Mobject)


def _top(h):
    """The outermost owner whose node holds `h`'s (itself when none does)."""
    from palladion.mobject.membership import owner_of

    seen = set()
    while (o := owner_of(h)) is not None and id(o) not in seen:
        seen.add(id(h))
        h = o
    return h


def _owners_above(h) -> list:
    from palladion.mobject.membership import owner_of

    out, seen = [], {id(h)}
    while (o := owner_of(h)) is not None and id(o) not in seen:
        seen.add(id(o))
        out.append(o)
        h = o
    return out


def _carries_updater(h):
    """The updater in force on `h` attached on the handle, once a play has run with `h` on
    the scene (its base taken by a play), else None."""
    from palladion.mobject.handle import is_taken

    log = h.__dict__.get("_updaters")
    if not log or not is_taken(h):
        return None
    on: dict[int, object] = {}
    for event, _own in log:
        if getattr(event, "item", False):
            continue
        if event.kind == "add":
            on[id(event.fn)] = event
        elif event.kind == "remove":
            on.pop(id(event.fn), None)
        elif event.kind == "clear":
            on.clear()
    return next(iter(on.values()), None)


def _where(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}" if site and site[1] > 0 else "its line"


def _read(name: str) -> str:
    from palladion.mobject.plain_reads import PROPERTIES, PROPERTY_READS

    return name if name in PROPERTIES or name in PROPERTY_READS else f"{name}(...)"


def _remedy(h, name: str) -> str:
    return (f"To place another object where {h!r} stands at this line, write that placement as an animation here, "
            f"whose reads are the engine's state when it starts (`s.play(other.animate(run_time=0).next_to({h!r}, "
            f"UP))`); `{h!r}.live.{_read(name)}` reads where it is at each instant, as the timeline plays")


def _refuse_unknown(h, name: str, x, mark: _Unknown) -> None:
    item = mark.item
    what = type(item).__name__
    site = _where(getattr(item, "site", None))
    whose = "" if x is h else f" ({x!r}, of its family or an owner above it)"
    file, line = call_site()
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after the {what} at {site}{whose}, which {mark.why}, so this line cannot "
              f"read where Manim's script would. {_remedy(h, name)}.", file, line)


def _refuse_updated(h, name: str, x, event) -> None:
    whose = "" if x is h else f" ({x!r}, of its family or an owner above it)"
    where = f" at {_where(event.site)}" if event is not None else ""
    file, line = call_site()
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after a play during which an updater{where} moves it{whose}: it moves "
              f"every frame, so this line cannot read where Manim's script would without running it. "
              f"{_remedy(h, name)}; inside the updater itself, read it from the updater's argument.", file, line)


__all__ = ["ScriptState", "current", "CODE"]
