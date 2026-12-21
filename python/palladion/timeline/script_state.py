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
where it stands), once a play has run with it on the scene; and a read of where an object
placed by avoidance stands (`avoid`), through anything that holds it or that it holds, once a
play has run: the build chooses its candidate from the obstacles' sweep (`_placed`); and a read
of where a play left an object whose edit read where a placed object stands (`_Replay`).

The end states are known only where proved (`ScriptState._decide`, the proved list), for a
play of one animation or of several that stand apart (below): a leaf, by its class and the shape of its arguments (the
progress its rate function leaves each member at when Manim finishes it, a reversal, a lag,
what it reads), is an entry pinned by a test against the release's own end state
(`tests/play_ends_manim.json`, CE 0.20.1), at the rate ends those records cover, and any
other leaf marks every object it touches unknown. A play of several animations (a group, a
Succession, `s.play(a, b)`) is answered leaf by leaf only where its animations stand apart
(`_apart`): each is on the list of those proved beside others (`_beside`) at a proved end,
no two touch a shared object (their families as identities, and the owners above each), and
none reads another object. Otherwise every object they touch is marked unknown (`_several`):
what Manim leaves on shared objects depends on each animation's begin and finish order, which
this build does not follow at the script's line. An animation that never writes its subject
(a flash, a wait) does not count. Unknown propagates: a replay whose subject or operand holds
an object not known leaves its subject unknown. A mark may leave some reads answered
(`_Unknown.reads`): an animation that writes only paint leaves the geometry known, and a
morph that aligns its object's points to another's leaves its box known and its points not.
A varying rate function (one that reads a tracker or the time) is never forced to a number:
its end is unknown, and only a read after it is refused.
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
_NOOP, _EDIT, _REPLACE, _PARTIAL, _UNKNOWN = "noop", "edit", "replace", "partial", "unknown"

# What a read reads, for a mark that leaves some reads answered (`_Unknown.reads`): paint, a
# box or position (what a morph's aligned points leave as they were), or the points
# themselves (everything else that reads the shape: a point, a curve, a length, a coordinate
# map); a copy reads everything.
_PAINT_READS = frozenset({
    "get_color", "get_colors", "get_fill_color", "get_fill_colors", "get_fill_opacity", "get_fill_opacities",
    "get_stroke_color", "get_stroke_colors", "get_stroke_width", "get_stroke_opacity", "get_stroke_opacities",
    "get_opacity", "get_sheen_direction", "get_sheen_factor", "get_style", "color", "fill_color", "stroke_color"})
_BOX_READS = frozenset({
    "get_critical_point", "get_edge_center", "get_corner", "get_center", "get_bounding_box", "get_top",
    "get_bottom", "get_right", "get_left", "get_zenith", "get_nadir", "length_over_dim", "get_width", "get_height",
    "get_depth", "get_coord", "get_x", "get_y", "get_z", "width", "height", "depth"})
_PAINT, _POINTS = frozenset({"paint"}), frozenset({"points"})
_PLACING = frozenset({"box", "points"})  # what a placement moves: every read but paint
# The reads a translation leaves as they were: on an object placed by avoidance as a whole (it,
# or an owner above it, avoids) they answer, since a placement only translates (package.fbs Avoid).
_TRANSLATION_FREE = frozenset({
    "get_width", "get_height", "get_depth", "length_over_dim", "width", "height", "depth", "get_length",
    "get_arc_length", "get_angle", "get_slope", "get_vector", "get_unit_vector", "get_num_points", "get_num_curves",
    "get_nth_curve_length", "get_nth_curve_length_pieces"})


def _category(name: str) -> str:
    if name in _PAINT_READS:
        return "paint"
    if name in _BOX_READS:
        return "box"
    return "whole" if name == "copy" else "points"


class _Decision:
    """What the leaf of a one-animation play does to the script state (`ScriptState._decide`):
    nothing, an edit of its subject's shadow that reads `operands`, the source of a
    replacement, a mark that leaves some reads answered (`reads`, on `marks`), or unknown
    (`why`)."""

    __slots__ = ("kind", "subject", "fn", "operands", "why", "reads", "marks")

    def __init__(self, kind, subject=None, fn=None, operands=(), why="", reads=None, marks=()):
        self.kind, self.subject, self.fn, self.operands = kind, subject, fn, operands
        self.why, self.reads, self.marks = why, reads, list(marks)

    @classmethod
    def edit(cls, subject, fn, operands):
        return cls(_EDIT, subject, fn, list(operands))

    @classmethod
    def unknown(cls, why: str):
        return cls(_UNKNOWN, why=why)

    @classmethod
    def partial(cls, marks, reads, why: str):
        return cls(_PARTIAL, why=why, reads=reads, marks=marks)


_NOOP_DECISION = _Decision(_NOOP)


class _Leaf:
    __slots__ = ("item", "decision", "cut")

    def __init__(self, item, decision: _Decision):
        self.item, self.decision, self.cut = item, decision, None


def _bystander(item) -> bool:
    """Whether a leaf never writes what it names (a wait, an add, its own shapes or copies),
    so it does not make a play one of several animations (`ScriptState._several`)."""
    from palladion.animation import add as _add
    from palladion.animation.indication import Circumscribe, Flash, FocusOn, ShowPassingFlashWithThinningStrokeWidth
    from palladion.animation.specialized import Broadcast

    from .animation import Hold, Wait

    return isinstance(item, (Wait, Hold, _add.Add, Flash, Circumscribe, Broadcast,
                             ShowPassingFlashWithThinningStrokeWidth, FocusOn))


def _paints_only(item) -> bool:
    """Whether a leaf writes its subject's paint alone at every instant, whatever its rate
    and whatever else the play does: an `.animate` chain of paint methods (its target's points
    are its subject's own, read at its line) or a FadeToColor."""
    from palladion.animation.transform import FadeToColor
    from palladion.mobject.animate import AnimationBuilder

    if type(item) is FadeToColor:
        return True
    return type(item) is AnimationBuilder and bool(item._calls) and not item._layout_calls and \
        not any(v._ops or v._values for v in item._views.views.values())


def _touched(item) -> list:
    """The objects a leaf writes: the one Manim animates where that is not its first
    argument (a TransformFromCopy's target, `_grouped_mobjects`), else its subjects."""
    grouped = getattr(item, "_grouped_mobjects", None)
    return list(grouped()) if callable(grouped) else list(getattr(item, "mobjects", ()) or ())


def _beside() -> frozenset:
    """The classes whose proved end (`ScriptState._decide`) holds beside other animations
    that touch nothing of theirs (`ScriptState._apart`), by class identity: each writes only
    its own family, from its own begin, and its end is the one it has alone. Their cases:
    "apart_moves" (AnimationBuilder), "apart_turns_and_paint" (Rotate, FadeToColor,
    ScaleInPlace), "apart_fade_ins" and "apart_fade_out_grow" (FadeIn, FadeOut,
    GrowFromCenter, SpinInFromNothing), "apart_reveals" (Create, DrawBorderThenFill, Write),
    "apart_indications" (Indicate, Wiggle, ApplyWave), "apart_succession", and the
    single-animation cases of each other class, whose leaves read nothing beside their own
    family: Rotating ("rotating"), GrowFromPoint, GrowFromEdge, GrowArrow ("grow_from_point",
    "grow_from_edge", "grow_arrow"), ShowPassingFlash ("apart_flash_fade_out"). TransformFromCopy
    (C3's ruling of 2026-12-17) at its partial end, its source counted with its target
    ("tfc_beside_fade_in", "tfc_beside_write"). Off it: the morphs that leave their source
    wearing a target (ReplacementTransform, FadeTransform), ShowIncreasingSubsets (a partial
    end), and `Do`. A move along a path stands apart in `ScriptState._apart` with its path counted
    in its family (C3's class 4, "apart_move_along_path"; "move_along_moving_path" refused)."""
    from palladion.animation.creation import Create, DrawBorderThenFill, Write
    from palladion.animation.fading import FadeIn, FadeOut
    from palladion.animation.growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, SpinInFromNothing
    from palladion.animation.homotopies import ApplyWave
    from palladion.animation.indication import Indicate, ShowPassingFlash, Wiggle
    from palladion.animation.rotation import Rotate, Rotating
    from palladion.animation.transform import FadeToColor, ScaleInPlace
    from palladion.mobject.animate import AnimationBuilder
    from palladion.morph.kin import TransformFromCopy

    return frozenset({AnimationBuilder, Rotate, Rotating, FadeToColor, ScaleInPlace, Indicate, GrowFromPoint,
                      GrowFromCenter, GrowFromEdge, GrowArrow, SpinInFromNothing, FadeIn, FadeOut, Create, Write,
                      DrawBorderThenFill, Wiggle, ApplyWave, ShowPassingFlash, TransformFromCopy})


def _written(item) -> str:
    """An animation's name as the author wrote it (`.animate` for a builder)."""
    from palladion.mobject.animate import AnimationBuilder

    return ".animate" if isinstance(item, AnimationBuilder) else type(item).__name__


def _number(v) -> float | None:
    """`v` as a float where it is known when the timeline is built (a number, or an expression
    of no free variable: `fading.known_number`); None for anything else (an expression of a
    tracker or the time is never forced: it varies)."""
    from palladion.animation.fading import known_number

    try:
        return known_number(v)
    except (TypeError, ValueError):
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


def _uncovered(r, ends) -> _Decision:
    """A proved entry at a rate end its records do not cover (`ends`)."""
    if r is None:
        return _Decision.unknown(_NO_NUMBER)
    said = " or ".join(f"{e:g}" for e in ends)
    return _Decision.unknown(f"ends where its rate function gives {r:g}, and its end is proved here only where it "
                             f"gives {said}")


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


_CONSTANT = ("Or pass the point it reads, taken at this line, instead of the object (`.move_to(c.get_center())`, "
             "`.next_to(c.get_top(), UP)`): a point read here is a constant, the state Manim's play reads when it builds "
             "its target at this line, so the play stands apart and answers. ")
_EARLIER = ("This is a read of state an earlier play left unknown: make that play's end known (a read right after it "
            "is refused, naming how) and this one answers again; the boundary-execution design will answer it as "
            "written. ")
_COPIED_POINTS = ("This is a read of a TransformFromCopy's points: its box and paint answer as Manim's (get_center, width, "
                  "get_color), so read those instead; a read of its points or a copy (whose points Manim aligns to the "
                  "source's) is served when the boundary-execution design lands. ")
_SPLIT = ("To read it here, play those animations in separate s.play calls: a read after a play of one animation "
          "answers where that play leaves the object, wherever this build knows its end, but the animations then run "
          "one after another instead of together, which changes the timing. ")


class _Unknown:
    """Why a handle's state at the script's line is not known: the item that left it so.
    `reads`: None where no read is known, else the kinds of read refused (`_category`: a
    paint-only writer leaves the geometry known, an aligning morph the box). `remedy`: a
    remedy of its own, given before the general ones (`_remedy`)."""

    __slots__ = ("item", "why", "reads", "remedy", "fields")

    def __init__(self, item, why: str, reads=None, remedy: str = "", *, fields=None):
        self.item, self.why, self.reads, self.remedy, self.fields = item, why, reads, remedy, fields

    def refuses(self, name: str) -> bool:
        if self.reads is None:
            return True
        kind = _category(name)
        if self.fields and kind == "paint":
            prop = name.removeprefix("get_")
            prop = prop.replace("opacities", "opacity").removesuffix("s")
            if prop in ("fill_opacity", "stroke_opacity", "stroke_width"):
                return prop in self.fields
            if prop in ("fill_color", "stroke_color"):
                return prop in self.fields or prop.replace("color", "opacity") in self.fields
        return kind == "whole" or kind in self.reads


class _ShadowUnavailable(Exception):
    """A handle cannot stand in an independent snapshot of this play."""


def _shadow_family(h):
    # Check before copying any member into the shared memo. Catching
    # _copied() afterwards could leave a partial answer for another play.
    from palladion.mobject.copying import _handles

    family = _handles(h)
    for member in family:
        refusal = getattr(type(member), "_copy_refusal", None)
        if refusal is not None and (why := refusal(member)):
            raise _ShadowUnavailable(why)
    return family


class ScriptState:
    """One play-form scene's shadows (the module's docstring)."""

    def __init__(self, scene):
        self._scene = weakref.ref(scene)
        self.memo: dict = {}  # copy_placed's memo: id(real handle or node) -> its shadow
        self.pinned: list = []  # every real a shadow or a mark names, alive as long as the state
        self.unknown: dict[int, _Unknown] = {}  # id(real) -> why its state is not known
        self.updated: dict[int, int] = {}  # id(real) -> the play an `AddUpdater` attached it at
        self._occupants = None  # ownership graph, lazy until the first ordered replacement
        self._introductions = []
        self._replacements: dict[int, list] = {}  # unresolved member -> possible later occupants
        self.plays = 0  # the plays applied
        self._frozen: list[dict] = []  # parallel scopes: id(real) -> its shadow as the scope began
        self._answers: dict[int, tuple] = {}  # id(handle) -> (weakref, version, what a read of it answers)
        self._temps: dict[int, weakref.ref] = {}  # copies made for one read, read as shadows (`_temporary`)
        self._replaying: _Replay | None = None  # the replay under way (`_carry_out`)

    # -- the shadows ---------------------------------------------------------------------
    def shadowed(self, h) -> bool:
        return id(h) in self.memo and _is_handle(self.memo[id(h)])

    def touch(self, h):
        """`h`'s shadow, made with its outermost owner's (and that owner's family) the first time."""
        got = self.memo.get(id(h))
        if got is not None and _is_handle(got):
            return got
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.plain_reads import Off

        top = _top(h)
        with Off():  # a copy reads what the objects hold, never the script's state
            family = _shadow_family(top)
            copy_placed(top, self.memo, family=family)
            self.pinned.extend(family)
            got = self.memo.get(id(h))
            if got is None:  # not reached from its owner (a part an owner holds beside its members)
                family = _shadow_family(h)
                copy_placed(h, self.memo, family=family)
                self.pinned.extend(family)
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
            return self.state(self._occupants.view(v) if self._occupants is not None else v)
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

    def mark_unknown(self, h, item, why: str, *, reads=None, remedy: str = "") -> None:
        """`h`'s family, and every owner above it, end the play in a state not known here
        (`reads`: the kinds of read refused, None for every read). A mark refusing every read
        stands over one that refuses some; two that refuse some refuse what either does."""
        from palladion.mobject.membership import reachable

        mark = _Unknown(item, why, reads, remedy)
        for real in reachable([h]) + _owners_above(h):
            self._mark(real, mark)

    def _mark(self, real, mark: _Unknown) -> None:
        cur = self.unknown.get(id(real))
        if cur is None or (cur.reads is not None and mark.reads is None):
            self.unknown[id(real)] = mark
        elif cur.reads is not None and not mark.reads <= cur.reads:
            self.unknown[id(real)] = _Unknown(cur.item, cur.why, cur.reads | mark.reads, cur.remedy)
        self.pinned.append(real)

    # -- a play ------------------------------------------------------------------------
    def _slots(self, play, leaves) -> None:
        """Apply ordered structural changes; fall back to possible occupants
        where determining the order would require solving the timeline.

        A replacement may edit one of several lists holding the same member,
        or remove the target from a different list. Never pick a list here.
        Mark those collections (not the target itself) unreadable. For an
        edit that can project onto changed slots, include every possible
        occupant, transitively, even within the same Succession.
        """
        from palladion.morph.transform import ReplacementTransform

        from .lens import can_project_slots, slot_sources
        from .owners import SequentialSlots
        from .scenelist import ManimRaises, Unmodelled

        for leaf in leaves:
            item = leaf.item
            if getattr(item, "introducer", False):
                self._introductions.extend(getattr(item, "_subjects_given", item.mobjects))
        scene = self._scene()
        if (type(play) is ReplacementTransform and not self._replacements and scene.frame_clock != "manim"
                and not scene._manim.members):
            if self._occupants is None:
                self._occupants = SequentialSlots(scene._manim)
            try:
                self._occupants.change(play, self._introductions)
            except (ManimRaises, Unmodelled):
                pass  # the compile gives the list-order diagnostic
            else:
                self._introductions.clear()
                return

        for leaf in leaves:
            item = leaf.item
            if isinstance(item, ReplacementTransform):
                source, target = item.mobject, item.target_mobject
                self._replacements.setdefault(id(source), []).append(target)
                mark = _Unknown(item, "can change this collection's slots",
                                remedy="Read a fresh Group of the intended members instead. ")
                for h in (source, target):
                    for ref in h._parents.values():
                        if (parent := ref()) is not None:
                            self._mark(parent, mark)
        if not self._replacements:
            return
        for leaf in leaves:
            item = leaf.item
            if leaf.decision.kind == _NOOP or not can_project_slots(item):
                continue
            seen = set()
            for subject in _touched(item):
                pending = list(slot_sources(subject, self._replacements))
                while pending:
                    source = pending.pop()
                    if id(source) in seen:
                        continue
                    seen.add(id(source))
                    for target in self._replacements[id(source)]:
                        self.mark_unknown(target, item, f"may reach {target!r} through a replaced slot of {subject!r}",
                                          reads=_PAINT if _paints_only(item) else None,
                                          remedy="Animate a fresh Group of the intended members instead. ")
                        if id(target) in self._replacements:
                            pending.append(target)
                        pending.extend(slot_sources(target, self._replacements))

    def played(self, item) -> None:
        """Replays `item`'s end state on the shadows, as Manim's play of it leaves its
        subjects, where it is a play of one animation on the proved list (`_decide`) or of
        several that stand apart (`_apart`), each then carried out as if played alone; every
        object any other play of several animations touches is marked unknown (`_several`), and so is
        what a leaf off the list touches, and the subject of a replay whose subject or operand
        holds an object not known (`_settle`)."""
        self.plays += 1
        leaves: list[_Leaf] = []
        self._leaves(item, leaves, end=None)
        acting = [leaf for leaf in leaves if not _bystander(leaf.item)]
        self._slots(item, leaves)
        if len(acting) > 1:
            why = self._apart(acting)
            if why is not None:
                self._several(acting, *why)
                return
        self._frozen.append({})  # one scope: operands read as the play began (`state`)
        try:
            for leaf in acting:
                if self._settle(leaf):
                    self._answers.clear()  # a read inside a replay may have kept an answer this edit changes
                    try:
                        self._carry_out(leaf)
                    except _ShadowUnavailable as e:
                        self.mark_unknown(leaf.decision.subject, leaf.item,
                                          f"has no independent snapshot at the script's line ({e})")
        finally:
            self._frozen.pop()
            self._answers.clear()

    def _apart(self, leaves: list) -> tuple[str, str] | None:
        """Why a play of several animations is not answered leaf by leaf, with a remedy of its
        own (or ""), or None where its
        animations stand apart (C3's ruling of 2026-12-17, option 1): each is on the list of
        those proved beside others (`_beside`, by class identity) and at an end the proved list
        knows (a noop or an edit; a TransformFromCopy's partial end, its target's points refused),
        no edit reads another object, and no two touch a shared object: neither one's family
        (as identities, at the play's line; a TransformFromCopy's source with its target) meets
        the other's or an owner above it. Manim then begins and finishes each on objects no other one writes or
        reads, so each ends as it would alone (play_ends_manim.json["apart_moves"],
        ["apart_fade_ins"], ["apart_reveals"], ["apart_indications"], ["apart_turns_and_paint"],
        ["apart_fade_out_grow"], ["apart_succession"], ["apart_flash_fade_out"],
        ["apart_owner_edit_after"], ["apart_constant_point"], ["apart_move_along_path"], ["siblings_in_one_owner"],
        ["tfc_beside_fade_in"], ["tfc_beside_write"]): each leaf
        is then carried out as alone, so what it leaves visible (a fade's clean-up, a flash's
        remover) is its own end's. A point read at the script's line (`move_to(c.get_center())`)
        is a constant, not an operand; a mobject argument is one. Two siblings share only an
        owner above both, whose reads span ends each proved. Refused cases: "together_operand", "together_nested",
        "together_mobject_operand", "together_off_list", "together_unknown_end",
        "tfc_source_faded_in", "tfc_source_written" and the other plays of several."""
        from palladion.mobject.membership import reachable

        from palladion.animation.movement import MoveAlongPath
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import TransformFromCopy
        from palladion.morph.transform import ReplacementTransform

        beside = _beside()
        seen: list[tuple[str, set, set]] = []
        for leaf in leaves:
            item, d = leaf.item, leaf.decision
            name = _written(item)
            copies = type(item) is TransformFromCopy  # its target's points stay refused (a partial end)
            along = type(item) is MoveAlongPath  # its path is read at its finish: counted with its mover
            if type(item) in (ReplacementTransform, FadeTransform, FadeTransformPieces):
                return (f"the {name} is a replacement beside other animations (it leaves its source wearing another "
                        "object's state, whose end this build follows only where it plays alone)", "")
            if type(item) not in beside and not along:
                return f"the {name} is not among the animations whose end this build knows beside others", ""
            if d.kind not in (_NOOP, _EDIT) and not (copies and d.kind == _PARTIAL):
                return (f"the {name} {d.why}" if d.why else f"the {name}'s end is not known here"), ""
            if d.kind == _EDIT and d.operands and not along:
                return (f"the {name} is given an object, {d.operands[0]!r}, whose state it reads when the play builds "
                        "its target, while another animation of the same play may change that object (an animation "
                        "with an object operand)", _CONSTANT)
            try:
                touched = _touched(item) + ([item.mobject] if copies else []) + ([item.path] if along else [])
                family = {id(x) for x in reachable(touched)}
            except ValueError:
                return f"the {name}'s objects are not known here", ""
            above = {id(x) for h in touched for x in _owners_above(h)}
            for other, fam, own in seen:
                if family & fam or family & own or fam & above:
                    return f"the {name} and the {other} touch a shared object", ""
            seen.append((name, family, above))
        return None

    def _several(self, leaves: list, reason: str, remedy: str = "") -> None:
        """A play of several animations that do not stand apart (`_apart`, `reason`): every
        object they touch is unknown, but where every animation touching it writes paint alone
        (`_paints_only`), whose geometry stays known. What Manim leaves there depends on the
        order each one begins and finishes in over the objects they share (a fade copies what an
        earlier animation left at its begin, the last `.animate` chain listed overwrites the
        others), which this build does not follow at the script's line."""
        names = [_written(leaf.item) for leaf in leaves]
        for i, leaf in enumerate(leaves):
            others = names[:i] + names[i + 1:]
            beside = (f"the {others[0]}" if len(others) == 1 else f"{len(others)} other animations "
                      f"({', '.join(sorted(set(others)))})")
            why = (f"plays beside {beside} in one play, where {reason}; this build answers a read after a play of "
                   "several animations only where each is one whose end it knows beside others and none touches an "
                   "object another writes or reads (what Manim leaves on shared objects depends on the order the "
                   "animations begin and finish in)")
            d = leaf.decision
            paint = _paints_only(leaf.item) or (d.kind == _PARTIAL and d.reads == _PAINT)
            for h in _touched(leaf.item):
                self.mark_unknown(h, leaf.item, why, reads=_PAINT if paint else None, remedy=_SPLIT + remedy)

    def _leaves(self, item, out: list, *, end) -> None:
        """`item`'s leaves in Manim's order, each with its decision. `end`: the progress a
        `ChangeSpeed` holding the leaf leaves it at (its own rate function remapped)."""
        from palladion.animation import updaters as _updaters
        from palladion.animation.indication import (Circumscribe, Flash, ShowPassingFlashWithThinningStrokeWidth)
        from palladion.animation.specialized import Broadcast
        from palladion.animation.speedmodifier import ChangeSpeed
        from palladion.mobject.animate import AnimationBuilder

        from .animation import Parallel, Sequential
        from .composition import AnimationGroup

        if isinstance(item, (Sequential, Parallel)):
            for it in item.items:
                self._leaves(it, out, end=None)
            return
        if isinstance(item, (Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth)):
            out.append(_Leaf(item, self._decide(item, end)))
            return
        if isinstance(item, AnimationGroup):
            # Manim's group begins every member at its own begin (a Succession each when it
            # is reached) and finishes each at its own end, whatever the group's rate
            # function (`AnimationGroup.finish`): play_ends_manim.json["group_there_and_back"].
            for a in item.animations:
                self._leaves(a, out, end=None)
            return
        if isinstance(item, ChangeSpeed):
            held = item.anim
            if isinstance(held, AnimationGroup):  # its members finish at their own ends ("speed_group")
                self._leaves(held, out, end=None)
                return
            # Manim's ChangeSpeed gives the held animation its own rate function remapped
            # (`set_rate_func`), which `finish` reads at 1: `numpy.piecewise(rate_func(t), ...)`
            # keeps the type of the rate's value (speedmodifier.py:197-201), so a rate whose
            # value at 1 is the int 1 (smooth, and any built on `min(..., 1)`) has its last
            # segment's 0.999... truncated to 0 and ends where it began
            # (play_ends_manim.json["speed_animate"]), and a float-valued one ends at 1. Proved
            # for an `.animate` chain with no lag, its lag the float 0.0 (Manim's default: an int
            # lag makes the rate's argument, and so its value, an int too), under linear, the held
            # rate or the one given ("speed_linear", "speed_linear_short"), and where the remap ends
            # at 0 ("speed_there_and_back").
            lag = getattr(held, "lag_ratio", 0)
            if type(held) is not AnimationBuilder or type(lag) is not float or lag:
                given = f" with lag_ratio={lag!r}" if type(held) is AnimationBuilder else ""
                out.append(_Leaf(held, _Decision.unknown(
                    f"is held by a ChangeSpeed, and the end of a {type(held).__name__} held so{given} is not proved "
                    "here")))
                return
            from palladion import rate as _rate

            if item.rate_func is _rate.linear:
                self._leaves(held, out, end=1.0)
                return
            try:
                r = _number(item._stand_in_rate(item.rate_func)(1.0))
            except Exception:  # noqa: BLE001 - a rate that cannot be read here: not known
                r = None
            if r is None:
                out.append(_Leaf(held, _Decision.unknown(_NO_NUMBER)))
                return
            if _snap(r) != 0.0:
                out.append(_Leaf(held, _Decision.unknown(
                    "is held by a ChangeSpeed whose remapped rate ends short of 0, where the release's end is not "
                    "proved here (its remap keeps the type of the rate's value, and an int 1 there ends it at 0)")))
                return
            self._leaves(held, out, end=0.0)
            return
        if isinstance(item, _updaters._UpdaterItem):
            if isinstance(item, _updaters._AddUpdater):
                from palladion.mobject.membership import reachable

                for real in reachable(list(item.mobjects)):
                    self.updated.setdefault(id(real), self.plays)
                    self.pinned.append(real)
            return
        if self._occupants is not None:
            from .lens import at_script_cut

            item = at_script_cut(item, self._occupants)
        out.append(_Leaf(item, self._decide(item, end)))

    def _decide(self, item, end) -> "_Decision":
        """The proved list, for the leaf of a play of one animation. Each entry is a class
        (exactly where its subclasses differ), the shape of its arguments and the rate ends
        its records cover, and names its cases in `timeline/tests/play_ends_manim.json` (CE
        0.20.1); each case is a parameter of `timeline/tests/test_play_ends.py`'s
        `test_a_read_after_a_proved_play_answers_the_releases_end_state` where it answers and
        of `test_a_read_after_a_play_off_the_list_is_refused_where_the_read_is_wrong` where it
        is refused. A leaf no entry takes is unknown."""
        from palladion.animation import add as _add, do as _do
        from palladion.animation.creation import Create, DrawBorderThenFill, ShowIncreasingSubsets, Write
        from palladion.animation.fading import FadeIn, FadeOut
        from palladion.animation.growing import GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, SpinInFromNothing
        from palladion.animation.homotopies import ApplyWave
        from palladion.animation.indication import (Circumscribe, Flash, FocusOn, Indicate, ShowPassingFlash,
                                                    ShowPassingFlashWithThinningStrokeWidth, Wiggle)
        from palladion.animation.movement import MoveAlongPath
        from palladion.animation.rotation import Rotate, Rotating
        from palladion.animation.specialized import Broadcast
        from palladion.animation.transform import FadeToColor, ScaleInPlace
        from palladion.layout.avoidance import Rechoose
        from palladion.mobject.animate import AnimationBuilder
        from palladion.morph.fade import FadeTransform, FadeTransformPieces
        from palladion.morph.kin import TransformFromCopy
        from palladion.morph.transform import ReplacementTransform

        from .animation import Hold, Wait

        kind = type(item)
        # Nothing to end: a wait, an add (on screen as it stands), a statement between plays
        # (an edit of a handle's base inside it is refused: test_play_form's base-edit test).
        # Cases "wait", "add".
        if kind in (Wait, Hold, _add.Add, _do.Do):
            return _NOOP_DECISION
        # A re-choice writes no authored translation: where its label stands is the
        # build's, and a read of that is refused as any read of a placed object is (`_placed`).
        if kind is Rechoose:
            return _NOOP_DECISION
        # Its own shapes, or copies of its subject; the subject is never written, at any rate.
        # Cases "flash", "circumscribe", "broadcast", "passing_flash_thinning", "focus_on".
        if kind in (Flash, Circumscribe, Broadcast, ShowPassingFlashWithThinningStrokeWidth, FocusOn):
            return _NOOP_DECISION
        # Its clean-up draws the whole path again (`pointwise_become_partial(start, 0, 1)`), at
        # any rate. Cases "passing_flash", "passing_flash_there_and_back".
        if kind is ShowPassingFlash:
            return _NOOP_DECISION
        # Its clean-up restores the source (`restore`) and the target it morphs is a copy, at
        # any rate. Cases "fade_transform", "fade_transform_there_and_back", "fade_transform_pieces".
        if kind in (FadeTransform, FadeTransformPieces):
            return _NOOP_DECISION
        if kind is AnimationBuilder:
            # `.animate`: Manim's target is built at the script's line; `finish` interpolates
            # to it at the rate's end. 1: the chain replayed; 0: as it was. Cases "animate",
            # "animate_operand", "animate_there_and_back", "animate_lagged", "group_there_and_back",
            # "speed_there_and_back", "speed_group", "speed_linear", "speed_linear_short".
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            if r == 1.0:
                return _Decision.edit(item.mobjects[0], lambda work: self._replay(item, work),
                                      _operands_of(item._calls))
            return _partway(r)
        if kind is Rotate:
            # A Transform to the turned copy: 1 turned, 0 as it was (the rate reversed where
            # it is). Cases "rotate", "rotate_reversed", "rotate_about_point".
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _NOOP_DECISION
            if r == 1.0:
                return _Decision.edit(item.mobjects[0], lambda work: work.rotate(
                    item.angle, item.axis, about_point=self.mapped(item.about_point)), _operands_of([item.about_point]))
            return _partway(r)
        if kind is Rotating:
            # Turned by `rate_func(1) · angle` from its start; its lag and
            # `reverse_rate_function` reach nothing. Cases "rotating" (1), "rotating_there_and_back"
            # (0), "rotating_reversed" (1).
            r = _ends(item, 1.0, None, rate_only=True)
            if r not in (0.0, 1.0):
                return _uncovered(r, (0, 1))
            return _Decision.edit(item.mobjects[0], lambda work: work.rotate(
                r * item.angle, item.axis, about_point=self.mapped(item.about_point), about_edge=item._edge),
                _operands_of([item.about_point]))
        if kind in (FadeToColor, ScaleInPlace, Indicate, GrowFromPoint, GrowFromCenter, GrowFromEdge, GrowArrow,
                    SpinInFromNothing):
            # A Transform to a copy edited by the subject's own methods (`_record`); an
            # introducer's edits build its start (`backwards`). At the end the shape is 1
            # (the edits) or 0 (as it was), each proved only where a record covers it:
            # FadeToColor 1 ("fade_to_color") and 0 ("fade_to_color_there_and_back"); ScaleInPlace
            # 1 ("scale_in_place"); Indicate 0 ("indicate"); the growths and SpinInFromNothing 0
            # ("grow_from_point", "grow_from_center", "grow_from_edge", "grow_arrow", "spin_in").
            # An introducer's shape 1 is its start, which `_record` does not draw whole
            # (SpinInFromNothing's turn and an arrow's tip are written beside it).
            r = _ends(item, 1.0, end)
            if r is None:
                return _Decision.unknown(_NO_NUMBER)
            shape = _snap(1.0 - r if item.backwards else r)
            covered = (0.0, 1.0) if kind is FadeToColor else (1.0,) if kind is ScaleInPlace else (0.0,)
            if shape not in covered:
                return _uncovered(shape, covered)
            if shape == 0.0:
                return _NOOP_DECISION
            return _Decision.edit(item.mobjects[0], lambda work: item._record(_Arguments(self, work)),
                                  _operands_of(item._read_handles()))
        if kind is FadeIn:
            # As it was where its rate ends at 1 (its faded start is built backwards); else
            # left at its faded start. Cases "fade_in_shift"; refused "fade_in_there_and_back",
            # "fade_in_reversed".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 1.0 else _Decision.unknown(
                "is a FadeIn whose rate function does not end at 1, which leaves its subject at its faded start"
                if r is not None else _NO_NUMBER)
        if kind is FadeOut:
            # Its clean-up interpolates back to progress 0 (`interpolate(0)`): as it was where
            # the rate gives 0 there. Cases "fade_out_shift", "fade_out_there_and_back"; refused
            # "fade_out_reversed".
            r = _ends(item, 0.0, None)
            return _NOOP_DECISION if r == 0.0 else _Decision.unknown(
                "is a FadeOut whose clean-up does not return it to its start (its rate function gives "
                f"{r:g} at 0)" if r is not None else _NO_NUMBER)
        if kind in (Create, Write, DrawBorderThenFill):
            # Drawn whole, as it was, where every member's progress ends at 1 (Write not
            # reversed). Cases "create", "write", "draw_border_then_fill"; refused
            # "create_reversed", "create_there_and_back".
            if getattr(item, "reverse", False):
                return _Decision.unknown("writes its members in the opposite order, whose end is not proved here")
            if kind is Write and end is None and not item.reverse_rate_function and "_lag_ratio" not in vars(item):
                # Write's default lag is nonnegative for every member
                # count; linear clamps all terminal progresses to 1.
                # Don't force lazy ink to count the members at play time.
                from palladion.rate import linear

                if item.rate_func is linear:
                    return _NOOP_DECISION
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r == 1.0 else _partway(r)
        if kind is ShowIncreasingSubsets:
            # Its members' opacity set by count (all shown at the end where its rate ends at 1),
            # its geometry as it was. Case "show_increasing_subsets".
            r = _ends(item, 1.0, end, rate_only=True)
            if r != 1.0:
                return _uncovered(r, (1,))
            return _Decision.partial(_touched(item), _PAINT, "sets its members' opacity as it shows them, which this "
                                                             "build does not follow at the script's line")
        if kind is Wiggle:
            # Scaled by there_and_back and turned by a wiggle of its progress, both 0 at
            # progress 0 and 1. Cases "wiggle", "wiggle_there_and_back".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r in (0.0, 1.0) else _partway(r)
        if kind is ApplyWave:
            # No wave at progress 0 or 1 (Manim's wave is clamped to 0 there). Cases
            # "apply_wave", "apply_wave_there_and_back".
            r = _ends(item, 1.0, end)
            return _NOOP_DECISION if r in (0.0, 1.0) else _partway(r)
        if kind is TransformFromCopy:
            # Manim morphs the target from a copy of the source with its progress reversed
            # (`interpolate(1 - alpha)`): both as they were where the rate gives 0 at 0, the
            # target's points aligned to the source's (its box as it was). Cases
            # "transform_from_copy", "transform_from_copy_there_and_back"; refused
            # "transform_from_copy_reversed" (the target left at the source, the source as it was).
            r = _ends(item, 0.0, None)
            if r != 0.0:
                return _partway(r)
            return _Decision.partial(_touched(item), _POINTS, "leaves its points aligned to another shape's, which "
                                                              "this build does not follow at the script's line")
        if kind is ReplacementTransform:
            # 1: the source left wearing the target's state; 0: as it was. Either way its
            # points are aligned to the target's (its box as it is). Cases
            # "replacement_transform", "replacement_transform_there_and_back".
            r = _ends(item, 1.0, end)
            if r == 0.0:
                return _Decision.partial([item.mobjects[0]], _POINTS, "leaves its points aligned to another "
                                                                      "shape's, which this build does not follow at "
                                                                      "the script's line")
            if r == 1.0:
                return _Decision(_REPLACE, item.mobjects[0], None, _operands_of([item.target_mobject]))
            return _partway(r)
        if kind is MoveAlongPath:
            # Moved to the path's point at `rate_func(1)`; lag and reversal reach nothing.
            # Cases "move_along_path" (1), "move_along_path_reversed" (0),
            # "move_along_path_there_and_back" (0).
            r = _ends(item, 1.0, None, rate_only=True)
            if r not in (0.0, 1.0):
                return _uncovered(r, (0, 1))

            def move(work):
                work.move_to(self.state(item.path).point_from_proportion(r))

            return _Decision.edit(item.mobjects[0], move, [item.path])
        return _Decision.unknown("is not among the animations whose end this build knows at the script's line")

    def _settle(self, leaf: _Leaf) -> bool:
        """Whether the leaf of a play of one animation is carried out on the shadows. A leaf
        off the list marks what it touches; a partial one marks its objects for the reads
        it leaves unknown; a replay whose subject, its family or an owner above it, or whose
        operand, holds an object not known (or one an updater moves, for an operand) marks
        its subject instead: what Manim's edit reads of it (a scale about its centre, a move
        next to it) is not known here."""
        d = leaf.decision
        if d.kind == _NOOP:
            return False
        if d.kind == _UNKNOWN:
            for h in _touched(leaf.item):
                self.mark_unknown(h, leaf.item, d.why)
            return False
        if d.kind == _PARTIAL:
            from palladion.morph.kin import TransformFromCopy

            copied = _COPIED_POINTS if type(leaf.item) is TransformFromCopy else ""
            for h in d.marks:
                self.mark_unknown(h, leaf.item, d.why, reads=d.reads, remedy=copied)
            return False
        from .settled import Cut

        leaf.cut = Cut.for_item(self, leaf.item) if d.kind == _EDIT else None
        why, remedy = None, ""
        if self._marked(d.subject, fields=leaf.cut is None):
            earlier = self._left(d.subject)
            why = f"edits {d.subject!r}, which holds an object {earlier or 'whose state at this line is not known here'}"
            remedy = _EARLIER if earlier else ""
        for op in d.operands if why is None else ():
            if self._occupants is not None:
                op = self._occupants.view(op)
            if self._operand_unknown(op, fields=leaf.cut is None):
                earlier = self._left(op)
                why = f"reads {op!r}, which {earlier or 'an updater moves, so its state at this line is not known here'}"
                remedy = _EARLIER if earlier else ""
                break
        if why is not None:
            self.mark_unknown(d.subject, leaf.item, why, remedy=remedy)
            return False
        return True

    def _left(self, h) -> str:
        """The earlier play that left `h` (a member, or an owner above it) not known, its
        animation and line; "" where none did (an updater moves it)."""
        from palladion.mobject.membership import reachable

        try:
            family = reachable([h]) + _owners_above(h)
        except ValueError:
            family = []
        for x in family:
            mark = self.unknown.get(id(x))
            if mark is not None:
                return (f"an earlier play left unknown (the {_written(mark.item)} at "
                        f"{_where(getattr(mark.item, 'site', None))}), and its end is not known here either")
        return ""

    def _marked(self, h, *, fields=True) -> bool:
        """Whether `h`, a member, or an owner above it holds a mark (`unknown`)."""
        from palladion.mobject.membership import reachable

        try:
            family = reachable([h])
        except ValueError:
            return True
        return any(id(x) in self.unknown and (fields or self.unknown[id(x)].fields is None)
                   for x in family + _owners_above(h))

    def _operand_unknown(self, h, *, fields=True) -> bool:
        """Whether a replay reading `h` would read a stale or moving state: `h`, a member, or
        an owner above it is unknown or moved by an updater."""
        from palladion.mobject.membership import reachable

        try:
            family = reachable([h])
        except ValueError:
            return True
        for x in family + _owners_above(h):
            if (id(x) in self.unknown and (fields or self.unknown[id(x)].fields is None)) or \
                    id(x) in self.updated or _carries_updater(x) is not None:
                return True
        return False

    def _carry_out(self, leaf) -> None:
        """Replays a leaf on its subject's shadow. Where the build places an object (`avoid`),
        the shadows hold it unplaced: a replay that reads where one stands, other than as an
        object the same placement moves with the subject as a whole (`_Replay.read`), leaves
        every object it moves at a place the script's line does not know, so the subject's
        geometry is marked unknown; what it reads of nothing placed (a shift, paint, a scale
        about the subject's own centre) answers as replayed. A replacement reads its target
        whole."""
        d = leaf.decision
        if d.kind == _REPLACE:
            self._replaced(leaf.item)
            target = d.operands[0] if d.operands else None
            placed = None if target is None else _placed(target)
            if placed is not None:
                self.mark_unknown(d.subject, leaf.item, f"reads {target!r}, and {_placed_why(target, placed)}",
                                  reads=_PLACING)
            return
        self._freeze(d.subject)
        work = self.touch(d.subject)
        outer, self._replaying = self._replaying, _Replay(self, d.subject)
        try:
            if leaf.cut is not None:
                leaf.cut.apply()
            else:
                d.fn(work)
                self._settle_bindings(leaf)
        except Exception as e:  # noqa: BLE001 - a port that cannot replay: the state is not known here
            self.mark_unknown(d.subject, leaf.item, f"could not be followed at the script's line "
                                                    f"({type(e).__name__}: {e})")
            return
        finally:
            replay, self._replaying = self._replaying, outer
        if replay.why:
            self.mark_unknown(d.subject, leaf.item, replay.why, reads=_PLACING)

    def settle_field(self, item, h, prop, result):
        """A single persistent write. A known overwrite clears just that field."""
        from .settled import TRANSFORM

        mark = self.unknown.get(id(h))
        fields = mark.fields if mark is not None else frozenset()
        if result is not None:
            shadow = self.memo[id(h)]
            if shadow.node is None:
                from palladion.theme.colors import _computed

                shadow._style[prop] = _computed(result) if prop.endswith("color") else result[0]
            else:
                setattr(shadow.node, prop, result if len(result) > 1 else result[0])
            if prop in TRANSFORM:
                shadow._cut_view = None
            if prop not in fields:
                return
            fields = fields - {prop}
        else:
            fields = fields | {prop}
        if not fields:
            self.unknown.pop(id(h), None)
            return
        reads = (_PLACING if fields & TRANSFORM else frozenset()) | (_PAINT if fields - TRANSFORM else frozenset())
        why = f"depends on a changing or unknown {', '.join(sorted(fields))} value at a timeline cut"
        self.unknown[id(h)] = _Unknown(item, why, reads, fields=fields)

    def _settle_bindings(self, leaf):
        """Non-path ports: restore live paint; refuse a partly persistent transform
        where a handle's own placement also edits its geometry."""
        from palladion.expr import Expr
        from palladion.mobject.animate import AnimationBuilder
        from palladion.mobject.membership import reachable

        from .compile import _follows, resumes_binding

        item, subject = leaf.item, leaf.decision.subject
        builder = type(item) is AnimationBuilder
        historical = self._scene().frame_clock == "manim"
        for real in reachable([subject]):
            node = real.node
            shadow = self.memo.get(id(real))
            if node is None or shadow is None:
                continue
            view = item._views.views.get(id(real)) if builder else None
            moves = bool(view._ops) if view is not None else not _paints_only(item)
            props = shadow.node.stated_properties()
            authored = node.stated_properties()
            restore = {}
            for prop in {**authored, **props}:
                old, new = authored.get(prop, ()), props.get(prop, ())
                if not any(isinstance(v, Expr) for value in (old, new) if isinstance(value, tuple) for v in value):
                    continue
                placement = prop in ("translation", "angle", "rotation", "scale")
                if resumes_binding(node, prop, historical=historical):
                    if not placement:
                        restore[prop] = old
                    elif moves:
                        self.mark_unknown(real, item, f"leaves the live {prop} binding in control at the cut; "
                                          "the complete transform is not a settled pose", reads=_PLACING)
                elif _follows(shadow.node, prop):
                    self.mark_unknown(real, item, f"captures a changing {prop} value at a timeline cut; "
                                      "the expression alone cannot preserve that snapshot",
                                      reads=_PLACING if placement else None if prop == "value" else _PAINT)
            if restore:
                shadow.node.replace_stated_properties({**props, **restore})

    def _replay(self, builder, work) -> None:
        for name, args, kwargs in builder._calls:
            getattr(work, name)(*[self.mapped(a) for a in args], **{k: self.mapped(v) for k, v in kwargs.items()})

    def _replaced(self, item) -> None:
        """Manim's source is left wearing the target's state, its points aligned to the
        target's: its shadow is a copy of the target as it stands, its box known and its
        points not; its members and owners are no longer known (Manim's are aligned to the
        target's family)."""
        from palladion.mobject.copying import copy_placed
        from palladion.mobject.membership import reachable
        from palladion.mobject.plain_reads import Off

        source, target = item.mobjects[0], item.target_mobject
        self._freeze(source)
        with Off():
            at_start = self.state(target)
            worn = copy_placed(at_start, {}, family=_shadow_family(at_start))
        mark = _Unknown(item, f"leaves {source!r} wearing {target!r}'s points, whose members and owners are not as "
                              f"they were: read {target!r}")
        for real in reachable([source])[1:] + _owners_above(source):
            self._mark(real, mark)
        self._mark(source, _Unknown(item, f"leaves {source!r} wearing {target!r}'s points aligned to its own, which "
                                          "this build does not follow at the script's line", _POINTS))
        self.memo[id(source)] = worn
        self.pinned.append(source)

    # -- a read ------------------------------------------------------------------------
    def answer(self, h, name: str, *, inside_edit: bool = False, copy_memo=None):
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
        if self._occupants is not None and h.node is None:
            view = self._occupants.view(h)
            if view is not h:
                there = self.answer(view, name, inside_edit=inside_edit, copy_memo=copy_memo)
                if copy_memo is not None:
                    copy_memo[id(h)] = there
                return view if there is None else there
        for scope in reversed(self._frozen):  # a port inside a parallel scope: as the scope began
            got = scope.get(id(h))
            if got is not None:
                if self._replaying is not None:
                    self._replaying.reads(got, name)
                if copy_memo is not None:
                    from palladion.mobject.copying import copy_placed

                    return copy_placed(got, copy_memo)
                return got
        from palladion.core.nodes import AVOIDS
        from palladion.mobject.copying import _handles
        from palladion.mobject.handle import MEMBERSHIP
        from palladion.mobject.membership import reachable

        # What a read of `h` answers changes only with a play (its marks and shadows), a
        # change of some family's members or an avoidance stated: kept per handle until then
        # (a shadow's own reads, inside a replay, are the many).
        version = (self.plays, MEMBERSHIP[0], AVOIDS[0])
        # A whole copy also reads companions and must populate the caller's memo,
        # even when a preceding geometry read could use the handle as-is.
        kept = self._answers.get(id(h)) if copy_memo is None else None
        if kept is not None and kept[0]() is h and kept[1] == version:
            if kept[2] == "self":
                return None
            if kept[2] == "shadow":
                return self.memo[id(h)]
        try:
            family = reachable([h]) if copy_memo is None else _handles(h)
        except ValueError:
            if inside_edit:
                return None
            raise
        partly = False  # a mark that leaves this read answered: the answer is not kept for another read
        placed = False
        whole = False  # a read a placement leaves answered, of an object it moves as a whole
        for x in _contributors(family):
            placed = placed or self.shadowed(x)
            mark = self.unknown.get(id(x))
            if mark is not None:
                if mark.refuses(name):
                    _refuse_unknown(h, name, x, mark)
                partly = True
            got = self.updated.get(id(x))
            if got is not None and self.plays > got:
                _refuse_updated(h, name, x, None)
            event = _carries_updater(x)
            if event is not None:
                _refuse_updated(h, name, x, event)
            if not _avoids(x):
                continue
            partly = True  # what a read answers depends on its name: not kept for another read
            if self._replaying is not None:  # it answers unplaced; the replay notes what it read
                self._replaying.read(h, name, x)
                continue
            # A shadow is read inside an answer: the read of the object it stands for is the one checked.
            if self._is_shadow(h):
                continue
            if name == "copy":  # a copy states the same avoidance, so the build places it too, if it holds it
                if id(x) not in {id(y) for y in family}:
                    _refuse_placed(h, name, x)
                continue
            if _category(name) == "paint":
                continue
            if name not in _TRANSLATION_FREE or not _moves_whole(h, x):
                _refuse_placed(h, name, x)
            whole = True
        if copy_memo is not None:
            return self._made_for_read(h, family, copy_memo)
        got = self.memo.get(id(h))
        if got is not None and _is_handle(got):
            if not partly:
                self._keep(h, version, "shadow")
            return got
        if whole:  # from a copy read as a shadow, whose own reads (a length through its ends) are not checked again
            return self._temporary(h)
        if not placed:
            if not partly:
                self._keep(h, version, "self")
            return None
        return self._made_for_read(h, _handles(h), {})

    def _is_shadow(self, h) -> bool:
        ref = self._temps.get(id(h))
        if ref is not None and ref() is h:
            return True
        return any(v is h for v in self.memo.values()) or any(v is h for f in self._frozen for v in f.values())

    def _temporary(self, h):
        """A copy of `h` as the script's line holds it, made for one read and read as a shadow,
        never kept as one: an object no play has taken is still the author's to edit, and a
        shadow kept of it would answer later reads from before those edits."""
        from palladion.mobject.copying import _handles

        memo: dict = {}
        got = self._made_for_read(h, _handles(h), memo)
        if len(self._temps) > 1024:
            self._temps = {k: r for k, r in self._temps.items() if r() is not None}
        for v in memo.values():
            if _is_handle(v):
                self._temps[id(v)] = weakref.ref(v)
        return got

    def _keep(self, h, version, decision: str) -> None:
        try:
            self._answers[id(h)] = (weakref.ref(h), version, decision)
        except TypeError:  # a handle no weak reference reaches: asked again each read
            pass

    def _made_for_read(self, h, family, memo):
        """A fresh graph for a whole copy or a read spanning several poses."""
        from palladion.mobject.copying import copy_at_poses
        from palladion.mobject.plain_reads import Off

        with Off():
            return copy_at_poses(h, family, self.memo, memo)


class _Replay:
    """Track reads whose value depends on unsolved placement."""

    __slots__ = ("_state", "_subject", "why")

    def __init__(self, state: ScriptState, subject):
        self._state, self._subject, self.why = state, subject, ""

    def _moves_subject(self, placed) -> bool:
        # Look up each owner in the existing maps instead of inverting
        # the entire history of a script at every play.
        for real in (self._subject, *_owners_above(self._subject)):
            if real is placed or self._state.memo.get(id(real)) is placed:
                return True
            if any(scope.get(id(real)) is placed for scope in self._state._frozen):
                return True
        return False

    def reads(self, h, name: str) -> None:
        """`read` for each object placed by avoidance that moves what a read of `h` answers."""
        from palladion.mobject.membership import reachable

        try:
            family = reachable([h])
        except ValueError:
            return
        for x in _contributors(family):
            if _avoids(x):
                self.read(h, name, x)

    def read(self, h, name: str, x) -> None:
        """A read of `h` named `name`, whose family or an owner above it holds `x`, placed by
        avoidance. Where `x` moves `h` as a whole the read is off by `x`'s placement alone: a
        size reads true, and a place reads true relative to a subject `x` moves as a whole too
        (whose own place is then not answered). Any other read leaves what the edit moves where
        the script's line does not know."""
        if self.why or _category(name) == "paint":
            return
        if name != "copy" and _moves_whole(h, x) and (name in _TRANSLATION_FREE or self._moves_subject(x)):
            return
        self.why = f"reads {h!r}, and {_placed_why(h, x)}"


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


def _contributors(family):
    """A collection has no owner, but each member's placement can depend on one."""
    from palladion.mobject.membership import owner_of

    seen = {id(x) for x in family}
    yield from family
    for x in family:
        while (x := owner_of(x)) is not None and id(x) not in seen:
            seen.add(id(x))
            yield x


def _owners_above(h) -> list:
    from palladion.mobject.membership import owner_of

    out, seen = [], {id(h)}
    while (o := owner_of(h)) is not None and id(o) not in seen:
        seen.add(id(o))
        out.append(o)
        h = o
    return out


def _avoids(h) -> bool:
    node = h.__dict__.get("node")
    return node is not None and getattr(node, "avoid", None) is not None


def _placed(h):
    """The object placed by avoidance that moves what a read of `h` answers (`h`, one of its
    family, or an owner above one), else None."""
    from palladion.mobject.membership import reachable

    try:
        family = reachable([h])
    except ValueError:
        return None
    return next((x for x in _contributors(family) if _avoids(x)), None)


def _moves_whole(h, x) -> bool:
    """Whether `x`'s placement moves `h` as a whole: `x` is `h` or an owner above it."""
    return x is h or any(o is x for o in _owners_above(h))


def _placed_why(h, x) -> str:
    how = "at the first candidate the build proves clear of its obstacles over their sweep, when the scene is built"
    if x is h:
        return f"avoid(...) places {h!r} {how}"
    return f"{h!r} moves with {x!r} (of its family or an owner above it), which avoid(...) places {how}"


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


# The reads `.live` serves as the engine's state at each instant (a box or a position, read
# from the node's box): `test_play_ends.py`'s live-remedy test builds each. A read of points
# (`get_start`, `get_boundary_point`, `get_midpoint`: points along the path) is served only on
# a path no clip warps, trims or morphs, and a colour or a copy not at all: no live form offered.
LIVE_READS = ("get_center", "get_critical_point", "get_edge_center", "get_corner", "get_top", "get_bottom",
              "get_right", "get_left", "get_zenith", "get_nadir", "get_x", "get_y", "get_z", "get_coord",
              "get_width", "get_height", "get_depth", "length_over_dim", "width", "height", "depth")


def _remedy(h, name: str) -> str:
    place = (f"To place another object where {h!r} stands at this line, write that placement as an animation here, "
             f"whose reads are the engine's state when it starts (`s.play(other.animate(run_time=0).next_to({h!r}, "
             f"UP))`)")
    if name in LIVE_READS:
        return f"{place}; `{h!r}.live.{_read(name)}` reads where it is at each instant, as the timeline plays"
    return (f"{place}. A read of {_read(name)} has no live form here: `.live` reads a box or a position (get_center, "
            "width, ...), and a path's points only where no clip warps, trims or morphs it for the whole scene, which "
            "a play whose end is not known here need not keep")


def _read_site(name: str):
    if name != "copy":
        return call_site()
    import copy
    import sys
    from palladion.expr import _internal

    frame = sys._getframe(1)
    while frame is not None and (_internal(frame.f_code.co_filename) or frame.f_globals is vars(copy)):
        frame = frame.f_back
    return (frame.f_code.co_filename, frame.f_lineno) if frame is not None else ("<unknown>", 0)


def _refuse_unknown(h, name: str, x, mark: _Unknown) -> None:
    item = mark.item
    what = _written(item)
    site = _where(getattr(item, "site", None))
    whose = "" if x is h else f" ({x!r}, of its family or an owner above it)"
    file, line = _read_site(name)
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after the {what} at {site}{whose}, which {mark.why}, so this line cannot "
              f"read where Manim's script would. {mark.remedy}{_remedy(h, name)}.", file, line)


def _refuse_placed(h, name: str, x) -> None:
    file, line = _read_site(name)
    left = (f" A copy of {h!r} leaves {x!r}, and with it the placement; a copy of {x!r} states the same avoidance, "
            "and the build places it too." if name == "copy" else "")
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after a play, and {_placed_why(h, x)}, so no line of the script knows "
              f"where it stands.{left} {_remedy(h, name)}.", file, line)


def _refuse_updated(h, name: str, x, event) -> None:
    whose = "" if x is h else f" ({x!r}, of its family or an owner above it)"
    where = f" at {_where(event.site)}" if event is not None else ""
    file, line = _read_site(name)
    raise DiagnosticError(
        CODE, f"{h!r}.{_read(name)} is read after a play during which an updater{where} moves it{whose}: it moves "
              f"every frame, so this line cannot read where Manim's script would without running it. "
              f"{_remedy(h, name)}; inside the updater itself, read it from the updater's argument.", file, line)


__all__ = ["ScriptState", "current", "CODE"]
