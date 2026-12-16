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

The end states are known only where proved (`ScriptState._decide`, the proved list): a
leaf of a play, by its class and the shape of its arguments (the progress its rate function
leaves each member at when Manim finishes it, a reversal, a lag, what it reads), is an
entry pinned by a test against the release's own end state (`tests/play_ends_manim.json`,
CE 0.20.1), and any other leaf marks every object it touches unknown. Groups are walked to
their leaves (Manim finishes each member at its own end, whatever the group's rate); a
ChangeSpeed gives its held animation its remapped end. Unknown propagates: a replay that
reads an unknown object, or one another leaf of the same play moves after the play began
(a path a move follows; an operand read inside a Succession), or a subject two leaves of
the play write, leaves its subject unknown too, except where the release's order is proved:
an as-was writer that finishes before the edit, or begins after it in one Succession, and
`.animate` chains on one subject, of which the play's last decides. A varying rate function (one that reads a
tracker or the time) is never forced to a number: its end is unknown, and only a read
after it is refused.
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


_NO_NUMBER = ("ends on a rate function that gives no number at its end (a rate that reads a tracker or the time "
              "varies, and a play's end is never forced from it)")
_NOOP, _EDIT, _REPLACE, _UNKNOWN = "noop", "edit", "replace", "unknown"


class _Decision:
    """What a leaf of a play does to the script state (`ScriptState._decide`): nothing, an
    edit of its subject's shadow that reads `operands` (`at`: as of the script's line, the
    leaf's begin, or the play's finish), the source of a replacement, or unknown (`why`)."""

    __slots__ = ("kind", "subject", "fn", "operands", "at", "why")

    def __init__(self, kind, subject=None, fn=None, operands=(), at="line", why=""):
        self.kind, self.subject, self.fn, self.operands, self.at, self.why = kind, subject, fn, operands, at, why

    @classmethod
    def edit(cls, subject, fn, operands, *, at: str):
        return cls(_EDIT, subject, fn, list(operands), at)

    @classmethod
    def unknown(cls, why: str):
        return cls(_UNKNOWN, why=why)


_NOOP_DECISION = _Decision(_NOOP)


class _Leaf:
    __slots__ = ("item", "sequential", "decision")

    def __init__(self, item, sequential: tuple, decision: _Decision):
        self.item, self.sequential, self.decision = item, sequential, decision


class _Overwrite:
    """A play's last `.animate` chain on a subject that overwrites earlier chains on it, as
    Manim's play leaves it; answered only where the build draws that end too, which the
    compile asks (`cowrites.refuse_composed_reads`) of the first read it answered."""
    __slots__ = ("play", "firsts", "last", "subject", "read")

    def __init__(self, play, firsts: list, last, subject):
        self.play, self.firsts, self.last, self.subject = play, firsts, last, subject
        self.read = None  # (handle, read's name, (file, line)): the first read answered through it


def _chain(leaf: _Leaf) -> bool:
    """Whether the leaf is an `.animate` chain replayed to its target (built at its line)."""
    from palladion.mobject.animate import AnimationBuilder

    return type(leaf.item) is AnimationBuilder and leaf.decision.kind == _EDIT


def _begins_after(first: _Leaf, later: _Leaf) -> bool:
    """Whether Manim begins `later` only once `first` has finished: both in one `Succession`,
    in members of it in that order (a Succession begins each member when the one before it
    finishes, `update_active_animation`; a group, lagged or not, begins every member at its
    own start)."""
    for a, b in zip(first.sequential, later.sequential):
        if a == b:
            continue
        return a[0] == b[0] and a[2] and b[1] > a[1]
    return False


def _writes_its_subject(item) -> bool:
    """Whether a leaf that ends where it began still interpolates its own subject while it plays
    (a fade, a reveal, an indication that moves it), which an edit of that subject in the same
    play races at Manim's finish; not one that draws its own shapes, waits or adds."""
    from palladion.animation import add as _add, do as _do
    from palladion.animation.indication import Circumscribe, Flash, FocusOn, ShowPassingFlashWithThinningStrokeWidth
    from palladion.animation.specialized import Broadcast

    from .animation import Hold, Wait

    return bool(getattr(item, "mobjects", None)) and not isinstance(
        item, (Wait, Hold, _add.Add, _do.Do, Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth,
               FocusOn))


def _number(v) -> float | None:
    """`v` as a float where it is a plain number; None for anything else (an expression of
    a tracker or the time is never forced: it varies)."""
    import numbers

    if isinstance(v, numbers.Real):
        return float(v)
    return None


def _ends(item, p: float, end, *, rate_only: bool = False) -> float | None:
    """The progress every member of `item` stands at at linear progress `p` (Manim's
    `get_sub_alpha` for each member, reversal included; `rate_only`: the rate function of
    `p` itself, for the animations that apply it so); `end` where a ChangeSpeed gave it.
    None where any member's is not a plain number or the members' differ (a lag under a
    rate function that does not hold its end)."""
    if end is not None:
        return _snap(end)
    try:
        if rate_only:
            values = [item.rate_func(p)]
        else:
            n = 1
            if getattr(item, "lag_ratio", 0):
                from palladion.mobject.membership import reachable

                n = max(1, len(reachable(list(item.mobjects))))
            values = [item.alpha(p, i, n) for i in range(n)]
    except Exception:  # noqa: BLE001 - a rate function that fails here: not known
        return None
    got = [_number(v) for v in values]
    if any(v is None for v in got) or max(got) - min(got) > _TOL:
        return None
    return _snap(got[0])


def _snap(r: float) -> float:
    """0 or 1 within rounding (a remapped rate's end is 1 - 1e-16), else `r`."""
    return 0.0 if abs(r) <= _TOL else 1.0 if abs(r - 1.0) <= _TOL else r


def _partway(r) -> _Decision:
    if r is None:
        return _Decision.unknown(_NO_NUMBER)
    return _Decision.unknown(f"ends partway to its target (its rate function gives {r:g} at the end)")


def _operands_of(values) -> list:
    """The handles among a replay's arguments, through lists, tuples and dicts."""
    from palladion.mobject.handle import Mobject

    out: list = []

    def walk(v):
        if isinstance(v, Mobject):
            out.append(v)
        elif isinstance(v, (list, tuple)):
            for x in v:
                walk(x)
        elif isinstance(v, dict):
            for x in v.values():
                walk(x)

    walk(values)
    return out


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
        self.overwrites: list[_Overwrite] = []  # every play's last chain that overwrote others (`_settle`)
        self.overwritten: dict[int, list] = {}  # id(real) -> the overwrites its state is answered through
        self._play = None  # the play `_settle` decides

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
        """Before a play edits `h`'s shadow: the play's snapshot of that shadow's top, so an
        operand read later in the same play reads it as the play began (`state`)."""
        if not self._frozen:
            return
        scope = self._frozen[-1]
        if id(h) in scope:
            return
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import Off

        top = _top(h)
        self.touch(top)  # the shadow first: the snapshot is of the state the play began with
        fresh: dict = {}
        with Off():
            copy_placed(self.memo[id(top)], fresh)
        for real in reachable([top]):
            s = self.memo.get(id(real))
            if s is not None and id(s) in fresh:
                scope.setdefault(id(real), fresh[id(s)])

    def mark_unknown(self, h, item, why: str) -> None:
        """`h`'s family, and every owner above it, end the play in a state not known here."""
        from palladion.mobject.membership import reachable

        mark = _Unknown(item, why)
        for real in reachable([h]) + _owners_above(h):
            self.unknown.setdefault(id(real), mark)
            self.pinned.append(real)

    # -- a play ------------------------------------------------------------------------
    def played(self, item) -> None:
        """Replays `item`'s end state on the shadows, as Manim's play of it leaves its
        subjects, where every leaf of it is on the proved list (`_decide`); every object a
        leaf off the list touches is marked unknown, and so is every subject of a leaf whose
        operand is unknown, is moved by another leaf of the play where the leaf reads it
        after the play began, or is written by two leaves of the play (`_settle`)."""
        self.plays += 1
        leaves: list[_Leaf] = []
        self._leaves(item, leaves, sequential=(), end=None)
        self._frozen.append({})  # one scope: operands read as the play began (`state`)
        self._play = item
        try:
            for leaf in self._settle(leaves):
                self._answers.clear()  # a read inside a replay may have kept an answer this edit changes
                self._carry_out(leaf)
        finally:
            self._frozen.pop()
            self._answers.clear()

    def _leaves(self, item, out: list, *, sequential: tuple, end) -> None:
        """`item`'s leaves in Manim's order, each with its decision. `sequential`: the
        Successions (and the timeline's `Sequential`s) it is inside, each as (its id, the
        member's index, whether it is a Succession), empty outside any; their members begin
        when reached, so an operand an earlier member moved is read after it moved. `end`: the progress a
        `ChangeSpeed` holding the leaf leaves it at (its own rate function remapped)."""
        from palladion.animation import updaters as _updaters
        from palladion.animation.indication import (Circumscribe, Flash, ShowPassingFlashWithThinningStrokeWidth)
        from palladion.animation.specialized import Broadcast
        from palladion.animation.speedmodifier import ChangeSpeed

        from .animation import Parallel, Sequential
        from .composition import AnimationGroup, Succession

        if isinstance(item, Sequential):
            for i, it in enumerate(item.items):
                self._leaves(it, out, sequential=sequential + ((id(item), i, False),), end=None)
            return
        if isinstance(item, Parallel):
            for it in item.items:
                self._leaves(it, out, sequential=sequential, end=None)
            return
        if isinstance(item, (Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth)):
            out.append(_Leaf(item, sequential, self._decide(item, end)))
            return
        if isinstance(item, AnimationGroup):
            # Manim's group begins every member at its own begin (a Succession each when it
            # is reached) and finishes each at its own end, whatever the group's rate
            # function (`AnimationGroup.finish`): play_ends_manim.json["group_there_and_back"].
            for i, a in enumerate(item.animations):
                inner = sequential + ((id(item), i, True),) if isinstance(item, Succession) else sequential
                self._leaves(a, out, sequential=inner, end=None)
            return
        if isinstance(item, ChangeSpeed):
            # Manim's ChangeSpeed remaps through numpy.piecewise, which keeps the type of the
            # rate function's value, and its finish reads the remap at the int 1: the end is
            # answered where the release's chain, run as the release runs it
            # (`speedmodifier.executed`), gives this build's remap for every member at the
            # finish, and is not known elsewhere (test_change_speed_truncated.py, its rows in
            # change_speed_truncated_manim.json).
            from palladion.animation.speedmodifier import _chain, executed
            from palladion.ir.diagnostics import DiagnosticError
            from palladion.timeline.compile import _parts

            held = _chain(item)[1]
            count = 1 if isinstance(held, AnimationGroup) else max(_parts(held), 1)
            try:
                pairs = [executed(item, 1, i, count) for i in range(count)]
            except DiagnosticError as e:
                out.append(_Leaf(held, sequential, _Decision.unknown(
                    f"is held by a ChangeSpeed whose remap this build cannot run as the release does ({e.code})")))
                return
            if any(abs(a - b) > 1e-9 for a, b in pairs):
                out.append(_Leaf(held, sequential, _Decision.unknown(
                    "is held by a ChangeSpeed whose remap the release truncates at its finish (numpy.piecewise keeps "
                    "the integer type of the rate function's value), so Manim draws it where this build does not")))
                return
            if isinstance(held, AnimationGroup):  # its members finish at their own ends (composition.py:102-104)
                self._leaves(held, out, sequential=sequential, end=None)
                return
            ends = {_snap(b) for _, b in pairs}
            if len(ends) != 1:
                out.append(_Leaf(held, sequential, _Decision.unknown(
                    "is held by a ChangeSpeed whose members end at different progress, which is not proved here")))
                return
            self._leaves(held, out, sequential=sequential, end=ends.pop())
            return
        if isinstance(item, _updaters._UpdaterItem):
            if isinstance(item, _updaters._AddUpdater):
                from palladion.mobject.membership import reachable

                for real in reachable(list(item.mobjects)):
                    self.updated.setdefault(id(real), self.plays)
                    self.pinned.append(real)
            return
        out.append(_Leaf(item, sequential, self._decide(item, end)))

    def _decide(self, item, end) -> "_Decision":
        """The proved list. Each entry is a class (exactly where its subclasses differ) and
        the shape of its arguments; each names the test that pins it, in
        `timeline/tests/test_play_ends.py`, and the release's own end state it is pinned
        against, in `timeline/tests/play_ends_manim.json` (CE 0.20.1), by row. A leaf no
        entry takes is unknown."""
        from palladion.animation import add as _add, do as _do
        from palladion.animation.creation import Create, DrawBorderThenFill, Write
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, SpinInFromNothing
        from palladion.animation.homotopies import ApplyWave
        from palladion.animation.indication import (Circumscribe, Flash, FocusOn, Indicate, ShowPassingFlash,
                                                    ShowPassingFlashWithThinningStrokeWidth, Wiggle)
        from palladion.animation.movement import MoveAlongPath
        from palladion.animation.rotation import Rotate, Rotating
        from palladion.animation.specialized import Broadcast
        from palladion.animation.transform import FadeToColor, ScaleInPlace
        from palladion.mobject.animate import AnimationBuilder
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import TransformFromCopy
        from palladion.morph.transform import ReplacementTransform

        from .animation import Hold, Wait

        kind = type(item)
        if end is not None and kind in (FadeOut, TransformFromCopy):
            # Their end is their progress at 0 (a clean-up's, a reversed morph's), which a
            # ChangeSpeed remaps too: not proved here.
            return _Decision.unknown("is held by a ChangeSpeed, whose remapped start is not proved here")
        # Nothing to end: a wait, an add (on screen as it stands), a statement between plays
        # (an edit of a handle's base inside it is refused: test_play_form's base-edit test).
        # test_play_ends.py::test_what_draws_its_own_shapes_or_waits_leaves_its_subject_as_it_was;
        # rows "wait", "add".
        if kind in (Wait, Hold, _add.Add, _do.Do):
            return _NOOP_DECISION
        # Its own shapes, or copies of its subject; the subject is never written, at any rate.
        # Same test; rows "flash", "circumscribe", "broadcast", "passing_flash_thinning", "focus_on".
        if kind in (Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth, FocusOn):
            return _NOOP_DECISION
        # Its clean-up draws the whole path again (`pointwise_become_partial(start, 0, 1)`), at
        # any rate. Same test; rows "passing_flash", "passing_flash_there_and_back".
        if kind is ShowPassingFlash:
            return _NOOP_DECISION
        # Its clean-up restores the source (`restore`) and the target it morphs is a copy, at
        # any rate. test_play_ends.py::test_a_fade_transform_leaves_both_as_they_were;
        # rows "fade_transform", "fade_transform_there_and_back", "fade_transform_pieces".
        if kind in (FadeTransform, FadeTransformPieces):
            return _NOOP_DECISION
        if kind is AnimationBuilder:
            # `.animate`: Manim's target is built at the script's line; `finish` interpolates
            # to it at the rate's end. 1: the chain replayed; 0: as it was.
            # test_play_ends.py::test_an_animate_chain_ends_at_its_target_or_where_it_began;
            # rows "animate", "animate_operand", "animate_there_and_back", "animate_lagged".
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            if r == 1.0:
                return _Decision.edit(item.mobjects[0], lambda work: self._replay(item, work),
                                      _operands_of(item._calls), at="line")
            return _partway(r)
        if kind is Rotate:
            # A Transform to the turned copy: 1 turned, 0 as it was (the rate reversed where
            # it is). test_play_ends.py::test_a_rotate_ends_turned_or_where_it_began;
            # rows "rotate", "rotate_reversed", "rotate_about_point".
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            if r == 1.0:
                return _Decision.edit(item.mobjects[0], lambda work: work.rotate(
                    item.angle, item.axis, about_point=self.mapped(item.about_point)),
                    _operands_of([item.about_point]), at="begin")
            return _partway(r)
        if kind is Rotating:
            # Turned by `rate_func(1) · angle` from its start, whatever the fraction; its lag
            # and `reverse_rate_function` reach nothing. test_play_ends.py::
            # test_a_rotating_turns_by_its_rates_end_and_ignores_reversal; rows "rotating",
            # "rotating_there_and_back", "rotating_reversed".
            r = end if end is not None else _ends(item, 1.0, None, rate_only=True)
            if r is None:
                return _Decision.unknown(_NO_NUMBER)
            return _Decision.edit(item.mobjects[0], lambda work: work.rotate(
                r * item.angle, item.axis, about_point=self.mapped(item.about_point), about_edge=item._edge),
                _operands_of([item.about_point]), at="begin")
        if kind in (FadeToColor, ScaleInPlace, Indicate, GrowFromPoint, GrowFromCenter, GrowFromEdge, GrowArrow,
                    SpinInFromNothing):
            # A Transform to a copy edited by the subject's own methods (`_record`); an
            # introducer's edits build its start (`backwards`). At the end the shape is 1
            # (the edits) or 0 (as it was). test_play_ends.py::
            # test_a_recorded_transform_ends_at_its_edits_or_where_it_began; rows "fade_to_color",
            # "scale_in_place", "indicate", "grow_from_point", "grow_from_center", "grow_from_edge",
            # "grow_arrow", "spin_in", "fade_to_color_there_and_back".
            r = _ends(item, 1.0, end)
            if r is None:
                return _Decision.unknown(_NO_NUMBER)
            shape = 1.0 - r if item.backwards else r
            if abs(shape) <= _TOL:
                return _NOOP_DECISION
            if abs(shape - 1.0) <= _TOL:
                return _Decision.edit(item.mobjects[0], lambda work: item._record(_Arguments(self, work)),
                                      _operands_of(item._read_handles()), at="begin")
            return _partway(shape)
        if kind is FadeIn:
            # As it was where its rate ends at 1 (its faded start is built backwards); else
            # left at its faded start. test_play_ends.py::test_a_fade_ends_as_it_was_only_where_its_rate_says;
            # rows "fade_in_shift", "fade_in_there_and_back", "fade_in_reversed".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 1.0 else _Decision.unknown(
                "is a FadeIn whose rate function does not end at 1, which leaves its subject at its faded start"
                if r is not None else _NO_NUMBER)
        if kind is FadeOut:
            # Its clean-up interpolates back to progress 0 (`interpolate(0)`): as it was where
            # the rate gives 0 there. Same test; rows "fade_out_shift", "fade_out_there_and_back",
            # "fade_out_reversed".
            r = _ends(item, 0.0, None)
            return _NOOP_DECISION if r == 0.0 else _Decision.unknown(
                "is a FadeOut whose clean-up does not return it to its start (its rate function gives "
                f"{r:g} at 0)" if r is not None else _NO_NUMBER)
        if kind in (Create, Write, DrawBorderThenFill):
            # Drawn whole, as it was, where every member's progress ends at 1 (Write not
            # reversed). test_play_ends.py::test_a_reveal_ends_as_it_was_only_drawn_whole;
            # rows "create", "write", "draw_border_then_fill", "create_reversed", "create_there_and_back".
            if getattr(item, "reverse", False):
                return _Decision.unknown("writes its members in the opposite order, whose end is not proved here")
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 1.0 else _partway(r)
        if kind is Wiggle:
            # Scaled by there_and_back and turned by a wiggle of its progress, both 0 at
            # progress 0 and 1. test_play_ends.py::test_a_wiggle_and_a_wave_end_as_they_began;
            # rows "wiggle", "wiggle_there_and_back".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r in (0.0, 1.0) else _partway(r)
        if kind is ApplyWave:
            # No wave at progress 0 or 1 (Manim's wave is clamped to 0 there). Same test; rows
            # "apply_wave", "apply_wave_there_and_back".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r in (0.0, 1.0) else _partway(r)
        if kind is TransformFromCopy:
            # Manim morphs the target from a copy of the source with its progress reversed
            # (`interpolate(1 - alpha)`): both as they were where the rate gives 0 at 0.
            # test_play_ends.py::test_a_transform_from_copy_leaves_both_as_they_were; rows
            # "transform_from_copy", "transform_from_copy_there_and_back".
            r = _ends(item, 0.0, None)
            return _NOOP_DECISION if r == 0.0 else _partway(r)
        if kind is ReplacementTransform:
            # 1: the source left wearing the target's state; 0: as it was.
            # test_play_ends.py::test_a_replacement_transform_leaves_the_source_wearing_the_target;
            # rows "replacement_transform", "replacement_transform_there_and_back".
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            if r == 1.0:
                return _Decision(_REPLACE, item.mobjects[0], None, _operands_of([item.target_mobject]), "begin")
            return _partway(r)
        if kind is MoveAlongPath:
            # Moved to the path's point at `rate_func(1)`, the path read as the play ends;
            # lag and reversal reach nothing. test_play_ends.py::
            # test_a_move_along_a_path_ends_at_its_rates_point_of_the_path; rows "move_along_path",
            # "move_along_path_reversed", "move_along_path_there_and_back", "move_along_moving_path".
            r = end if end is not None else _ends(item, 1.0, None, rate_only=True)
            if r is None:
                return _Decision.unknown(_NO_NUMBER)
            if not -_TOL <= r <= 1.0 + _TOL:
                return _partway(r)

            def move(work):
                work.move_to(self.state(item.path).point_from_proportion(min(max(r, 0.0), 1.0)))

            return _Decision.edit(item.mobjects[0], move, [item.path], at="finish")
        return _Decision.unknown("is not among the animations whose end this build knows at the script's line")

    def _settle(self, leaves: list) -> list:
        """The play's leaves to carry out, in order, after the marks: a leaf off the list
        marks what it touches; a replay whose operand is unknown, or that reads an operand
        another leaf of the play moves after the play began (`at` "finish" always; "begin"
        inside a Succession), or whose subject another leaf of the play writes, marks its
        subject instead. Two writers whose order the release proves are not a race: an
        as-was writer (a leaf that ends where it began) that finishes before the edit, or
        that begins after it in one Succession (its start copy is taken after the edit,
        play_ends_manim.json["succession_fade_after_move"]; a lagged group begins every
        member at once, "lagged_group_fade_after_move"); and `.animate` chains on one
        subject, every one of whose targets Manim builds at its line: Manim interpolates
        each animation every frame in the play's order, a finished one held at its end, so
        the play's last chain decides, whichever finishes first ("two_writers",
        "two_writers_last_finishes_first"), and only that one is carried out; a read
        through it is kept only where the build draws that end too, which the compile asks
        (`cowrites.refuse_composed_reads`: "two_paint_writers" kept,
        "two_paint_writers_keys_differ" refused)."""
        from palladion.mobject.membership import reachable

        def fam(h) -> set:
            """What `h` reads: its family and every owner above it (an owner that moves moves it)."""
            try:
                return {id(x) for x in reachable([h])} | {id(x) for x in _owners_above(h)}
            except ValueError:
                return {id(h)}

        def own(h) -> set:
            """What a leaf with subject `h` writes: its family (two subjects under one owner do not
            write each other)."""
            try:
                return {id(x) for x in reachable([h])}
            except ValueError:
                return {id(h)}

        writes = []  # (leaf, the ids its subjects reach, whether it ends where it began)
        for leaf in leaves:
            d = leaf.decision
            if d.kind == _NOOP and _writes_its_subject(leaf.item):
                # It ends where it began, but Manim finishes it in order beside the others: an
                # edit of the same object in the same play may finish before it, and be undone.
                writes.append((leaf, own(leaf.item.mobjects[0]), True))
            elif d.kind == _UNKNOWN:
                ids: set = set()
                for h in getattr(leaf.item, "mobjects", ()) or ():
                    ids |= own(h)
                writes.append((leaf, ids, False))
            elif d.kind in (_EDIT, _REPLACE):
                writes.append((leaf, own(d.subject), False))
        order = {id(leaf): i for i, leaf in enumerate(leaves)}  # Manim's finish order
        out = []
        for leaf in leaves:
            d = leaf.decision
            if d.kind == _NOOP:
                continue
            if d.kind == _UNKNOWN:
                self._unknown(leaf.item, d.why)
                continue
            mine = own(d.subject)
            why = None
            # One that ends where it began and finishes before this one, or begins after it in
            # one Succession, leaves this one's end; any other writer of the same object in the
            # play is not proved here, but `.animate` chains on this same subject.
            rivals = [other for other, ids, as_was in writes
                      if other is not leaf and mine & ids
                      and not (as_was and (order[id(other)] < order[id(leaf)] or _begins_after(leaf, other)))]
            overwrite = None
            if rivals and _chain(leaf) and all(_chain(o) and o.decision.subject is d.subject for o in rivals):
                if any(order[id(o)] > order[id(leaf)] for o in rivals):
                    continue  # a later chain on the subject decides: this one leaves nothing
                overwrite = _Overwrite(self._play, [o.item for o in rivals], leaf.item, d.subject)
            elif rivals:
                why = (f"is one of two animations of this play that write {d.subject!r} or its family, "
                       "whose end together is not proved here")
            for op in d.operands if why is None else ():
                if self._operand_unknown(op):
                    why = f"reads {op!r}, whose state at this line is not known here"
                    break
                if d.at == "line" or (d.at == "begin" and not leaf.sequential):
                    continue  # read as the play (or the line) began: the play's snapshot
                if any(other is not leaf and fam(op) & ids for other, ids, _ in writes):
                    why = (f"reads {op!r} as {'the play ends' if d.at == 'finish' else 'it begins inside a Succession'}"
                           ", and another animation of this play moves it")
                    break
            if why is not None:
                self._unknown(leaf.item, why, subjects=[d.subject])
                continue
            if overwrite is not None:
                self.overwrites.append(overwrite)
                for real in reachable([d.subject]):
                    self.overwritten.setdefault(id(real), []).append(overwrite)
                    self.pinned.append(real)
            out.append(leaf)
        return out

    def _operand_unknown(self, h) -> bool:
        """Whether a replay reading `h` would read a stale or moving state: `h`, a member, or
        an owner above it is unknown or moved by an updater."""
        from palladion.mobject.membership import reachable

        try:
            family = reachable([h])
        except ValueError:
            return True
        for x in family + _owners_above(h):
            if id(x) in self.unknown or id(x) in self.updated or _carries_updater(x) is not None:
                return True
        return False

    def _carry_out(self, leaf) -> None:
        d = leaf.decision
        if d.kind == _REPLACE:
            self._replaced(leaf.item)
            return
        self._freeze(d.subject)
        work = self.touch(d.subject)
        try:
            d.fn(work)
        except Exception as e:  # noqa: BLE001 - a port that cannot replay: the state is not known here
            self._unknown(leaf.item, f"could not be followed at the script's line ({type(e).__name__}: {e})",
                          subjects=[d.subject])

    def _replay(self, builder, work) -> None:
        for name, args, kwargs in builder._calls:
            getattr(work, name)(*[self.mapped(a) for a in args], **{k: self.mapped(v) for k, v in kwargs.items()})

    def _replaced(self, item) -> None:
        """Manim's source is left wearing the target's state: its shadow is a copy of the
        target as it stands; its members are no longer known (Manim's are aligned to the
        target's family)."""
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import Off

        source, target = item.mobjects[0], item.target_mobject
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

    def _unknown(self, item, why: str, *, subjects=None) -> None:
        for h in (getattr(item, "mobjects", ()) or ()) if subjects is None else subjects:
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
        through = []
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
            through += self.overwritten.get(id(x), ())
        if through and not inside_edit:
            site = call_site()
            for cond in through:  # the compile refuses it where the build does not draw Manim's end
                if cond.read is None:
                    cond.read = (h, name, site)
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
    from palladion.mobject.constant_points import READS as POINT_READS
    from palladion.mobject.plain_reads import PROPERTIES, READS

    place = (f"To place another object where {h!r} stands at this line, write that placement as an animation here, "
             f"whose reads are the engine's state when it starts (`s.play(other.animate(run_time=0).next_to({h!r}, "
             f"UP))`)")
    if (name in READS or name in PROPERTIES) and name not in POINT_READS:  # a box or a position: `.live` serves it
        return f"{place}; `{h!r}.live.{_read(name)}` reads where it is at each instant, as the timeline plays"
    # `.live` serves a read of points only on a path no clip warps, trims or morphs
    # (`mobject/constant_points.py`), and a colour or a copy not at all: no live form is offered.
    return (f"{place}. A read of {_read(name)} has no live form here: `.live` reads a path's points only where no "
            "clip warps, trims or morphs it for the whole scene, which a play whose end is not known here need not "
            "keep")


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
