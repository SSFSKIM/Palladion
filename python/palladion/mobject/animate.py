"""`mob.animate`: Manim's builder of a change, as an animation of the timeline (C3 AD5, AD7; owner V3).

`sq.animate.shift(UP).scale(2)` is an `Animation`: `run_time` 1, `rate_func` smooth,
unless `sq.animate(run_time=..., rate_func=..., lag_ratio=...)` gives them, once,
before the first method. It describes a change, not a target copy (AD5): each method
runs when it is written, on a *view* of the handle's family whose reads are the
engine's state when the animation starts (captured reads, AD7: before activation) and
whose edits are recorded, not made. At the compile each node the edits reach gets
progress clips: the composed map `x -> A x + b` of its edits applied to its current
transform, so a chain needs no bookkeeping and two in sequence compose (a scale by 2
then by 3 ends at 6), and each paint setter a tween from the current value.

What Manim interpolates (points along straight lines from start to target) this
equals for moves, scales and stretches. Differences, named:

- A turn turns the object (`AD7`): Manim's `.animate.rotate` carries points along
  chords. The turn is about the composed map's fixed point, so the ends are Manim's.
- Manim builds the target when the line is written; here the reads are the state when
  the animation starts (a `.animate` written before an earlier change of the same
  object starts from that change's end, as a `Succession` of `ApplyMethod` does).
- Manim's builders share the object's one target, so of two chains written for one play
  it plays only the later one's calls; here each chain applies its own. Where two chains
  set the same property over the same frames, the one that starts later takes it over from
  where it is then, and of two that start together the one written later has it
  (`timeline.takeover`); moves of one object add up (`timeline.moves`).
- Reads that need the points themselves (`get_start`, `point_from_proportion`, a
  boundary point) and a read after a turn in the same chain are refused: the engine
  reads boxes, and the box of a turned shape is not the turn of its box. So are edits
  of control points (a warp's, AD8), and a change of a collection's members, which is
  not a value of progress (`Add`, `FadeIn`, `FadeOut`).
- `set_z_index`, `set_order` and `visible` are no values of progress either: they hold
  from the frame the chain starts in, and the rest of it takes its time.
- `lag_ratio` starts the letters of one text one after another, and the members of a
  collection, a text among them whole, where Manim counts every letter of it (`lag.py`).
- `put_start_and_end_on` and `Line.set_angle` read the line's two ends themselves (its
  own points under its node's world transform captured at the start) and move them
  along Manim's chords, the family following by the similarity that carries the ends
  (`lowering._ends_changes`).

A layout container (V8) declares, by `_layout_method(name)`, the methods it turns into
one key pose of its own: the builder keeps those calls, in chain order, and hands
them to the container at the hand-over (`_layout_adopt`, which may return the undo of
that adoption, run if the compile after it fails), for presence
(`_layout_presence`) and at the compile (`_layout_pose`, given the core scene the pose
is declared on).

The same views give `mob.live` (reads of the engine's state at each instant, AD6;
edits refused) and `a.always.next_to(b, UP)`, which is `a.next_to(b.live, UP)`.
"""

from __future__ import annotations

import copy
import functools
import itertools
import numbers
from collections.abc import Mapping, MutableMapping, MutableSequence, Sequence, Set
from contextvars import ContextVar
from dataclasses import dataclass, replace

import numpy as np

from palladion import expr as X
from palladion.compat import idioms
from palladion.core import PLACING
from palladion.core.nodes import CutterPlace, ReadTarget, own_drawing
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import PropertyId
from palladion.paint import node as _gradients
from palladion.paint.gradients import Paint
from palladion.theme import constants as C
from palladion.theme.colors import _computed, linear_to_srgb, srgb_to_linear
from palladion.theme.colors import color as _color
from palladion.timeline.animation import Animation, Change, _length

from . import at_line, baseline, turn_to
from .at_line import IN_PLACE
from .frame import _alike, add, affine_vector, along_axes, less, mul
from . import constant_points as CP
from . import manim_math as mm
from .edits import name as _named
from .lag import is_typeset, lag_index, lag_units
from . import stepping as _stepping
from . import style as _style
from .lowering import _check_edit, _from_current, _placement_changes, _toward, _toward_arc
from .frame import in_plane, tilts
from .spin import lie_flat
from .placement import OWN_READS_LIVE, _box_extremum
from .style import STROKE_WIDTH_UNIT, SURFACE_PAINT, _is_zero, _one_value, _paint_color, undrawn_field
from .values import Lin, as_point, fold, is_expr, lin_mid, lin_reduce, lin_sub, point, split_constant
from .membership import members_now, owner_of
from .cuts import is_cutter
from .handle import Mobject, lamp_of

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


# The order of a chain's edits across its views: each recorded operation ends with the next
# number, so a member's edit is placed after the owner's edits written before it
# (`lowering._in_start_frame`). Compared only between the views of one chain.
_SEQ = itertools.count()

# Manim's methods that change a collection's members or their order.
FAMILY_METHODS = ("add", "insert", "remove", "add_to_back", "sort", "invert", "shuffle", "submobjects",
                  "add_background_rectangle")
ANIMATION_ARGS = ("run_time", "rate_func", "lag_ratio", "key", "suspend_mobject_updating")
# `.animate`'s maps of the points, to the animation that is each (Manim's `ApplyMethod` of it).
POINTWISE_FORMS = {"apply_function": "ApplyPointwiseFunction", "apply_complex_function": "ApplyComplexFunction"}
# A handle's own bookkeeping, which a view sets itself or shares as it is (every other attribute
# has its handles rebound to the chain's views, `_Views._make`). A typeset's own paint (`_own_paint`)
# is copied once: the chain's own record, whose later edits the real one's does not follow.
VIEW_BOOKKEEPING = frozenset(("_submobjects", "_parents", "_taken_by", "_style", "_background", "_pts",
                              "_unfilled", "_fill_said", "_stroke_forms",
                              "_points", "_z_index", "_visible", "node", "_vs", "_real", "_ops", "_paint", "_values",
                              "_turned", "_members_seen", "_made_from", "_on_demand", "_drawn_whole",
                              "_members_view", "_own_paint", "_casts", "_said_casts", "_cast_ends", "_cast_nodes",
                              "_casts_become", "_says", "_bent_by", "_bent_in", "_laid_under", "_laid_over", "_cut_along", "_cut_said", "_own_time", "_said_time"))
# The commonest types of a handle's attributes, none of which holds a handle (`_Views._rebound`).
_ENDS = "ends", "pose"  # edits of a view that leave it at a place of their own, which nothing after them in the chain reads
_HOLDS_NOTHING = frozenset((type(None), bool, int, float, str, bytes, np.ndarray))
_HOLDERS = frozenset((dict, list, tuple, set, frozenset))
# Manim's methods that place or transform the handle as a whole: on a container, its own node,
# which carries its members (every other call of a chain is taken to edit the family).
NODE_ONLY = frozenset((
    "shift", "move_to", "next_to", "to_edge", "to_corner", "center", "align_on_border", "align_to", "set_coord",
    "set_x", "set_y", "set_z", "match_coord", "match_x", "match_y", "match_z", "scale", "rotate", "turn_to",
    "rotate_about_origin", "flip", "stretch", "stretch_about_point", "apply_matrix", "rescale_to_fit",
    "scale_to_fit_width", "scale_to_fit_height", "scale_to_fit_depth", "stretch_to_fit_width",
    "stretch_to_fit_height", "stretch_to_fit_depth", "set_width", "set_height", "set_depth", "match_dim_size",
    "match_width", "match_height", "match_depth", "replace", "surround", "place_in"))
_TOL = 1e-12
# What `place_in` found where a chain was written, for its calls recorded again (`_replay_views`).
PLACED_AGAIN: ContextVar = ContextVar("palladion_place_in_again", default=())


class AnimatePointwiseRefused(DiagnosticError, NotImplementedError):
    """`.animate.apply_function(f)` / `.animate.apply_complex_function(f)` (MANIM_FORM_UNSUPPORTED)."""


class AnimateArgumentRefused(DiagnosticError, TypeError):
    """An argument of Manim's `.animate(...)` whose meaning is Python per frame (MANIM_FORM_UNSUPPORTED)."""


def _path_arc(path_arc, axis) -> float | None:
    """Manim's `.animate(path_arc=a, path_arc_axis=axis)` (the `Transform` its builder makes,
    `path_along_arc(a, axis)` of utils/paths.py, 0.20.1) as the signed arc about OUT that the
    lowering draws, or None for Manim's straight path (|a| below 0.01). The arc's angle is a
    number; its axis is OUT or IN (a turn in the plane of the screen)."""
    from palladion.expr import call_site

    a = fold(path_arc)
    if is_expr(a) or not isinstance(a, (int, float)):
        raise AnimateArgumentRefused("MANIM_FORM_UNSUPPORTED", f".animate(path_arc={path_arc!r}): the arc is a number "
                                     "of radians here, the same for the whole animation, as Manim reads it once",
                                     *call_site())
    a = float(a)
    if abs(a) < 0.01:  # Manim's STRAIGHT_PATH_THRESHOLD: straight, the axis not read
        return None
    ax = np.asarray(axis, dtype=float).reshape(-1)
    if ax.shape == (3,) and not np.any(ax):  # Manim's `normalize(axis, fall_back=OUT)`
        ax = np.asarray(C.OUT, dtype=float)
    if ax.shape != (3,) or abs(ax[0]) > 1e-12 or abs(ax[1]) > 1e-12 or ax[2] == 0:
        raise AnimateArgumentRefused(
            "MANIM_FORM_UNSUPPORTED", f".animate(path_arc_axis={tuple(axis)}): an arc about an axis out of the plane of "
            "the screen moves the points out of it; give path_arc_axis=OUT (or IN, the arc the other way)",
            *call_site())
    return a if ax[2] > 0 else -a


class AnimationBuilder(Animation):
    """`mob.animate`: records the methods as one change of `mob`'s family.

    On the native timeline, shift, turn, stretch and scale map a live place,
    even after the play. To replace it instead, use `mob.animate.move_to(point)`
    (or `set_x` for x alone). An explicit hold resumes the binding at the cut.

    `text.animate(lag_ratio=.2).shift(UP)` starts its letters one after another;
    `group.animate(lag_ratio=.2)` its members, a text among them one member whole.
    """

    _mapped_props = PLACING
    _path_arc = None  # Manim's `path_arc`, signed about OUT; None for the straight path (`_path_arc`)

    def __init__(self, mobject):
        super().__init__(mobject)
        self._views = _Views(captured=True, builder=self)
        self._calls: list[tuple] = []  # every method of the chain, (name, args, kwargs)
        self._layout_calls: list[tuple] = []  # those a layout container makes a key pose of
        self._sealed = False  # animation arguments come once, before the first method
        self._adopted: list | None = None  # the handles the container's adoption brought in
        self._edits_family = False  # a call of the chain edits its handle's family (not NODE_ONLY)
        self._ends_nodes: list = []  # the nodes whose own points `put_start_and_end_on` read (`_check`)

    def _replay_views(self, views):
        """Re-record calls on the operands at this item, not their authored
        nodes. The original calls and timeline identities remain the model’s."""
        def operand(arg):
            if id(arg) in views:
                return views[id(arg)]
            if type(arg) in (list, tuple):
                return type(arg)(operand(x) for x in arg)
            return arg

        for v in self._views.views.values():  # it says again whether each has a fill
            v._real.__dict__.get("_fill_said", {}).pop(self._made_seq, None)
        real = operand(self.mobject)
        for name, _, _ in self._calls:  # a method of its class, whose parts by name an earlier morph has made others
            if not hasattr(type(real), name) and hasattr(type(self.mobject), name):
                raise NotImplementedError(
                    f"TRANSFORM_CONSUMER: `.animate.{name}(...)` at {self.site[0]}:{self.site[1]}, of {self.mobject!r}, which "
                    f"an earlier play has left showing another object: that is no {type(self.mobject).__name__}, and has no "
                    f"{name}. Use ReplacementTransform(mob, other) for the earlier play, and other.animate.{name}(...) here.")
        replay = AnimationBuilder(real)(lag_ratio=self.lag_ratio)
        vars(replay)["_made_seq"] = self._made_seq  # the author's line, where `fills` answers
        token = PLACED_AGAIN.set(tuple(self.__dict__.get("_placed_in", ())))
        if "_placements" in vars(self):  # where `set(placement=...)` found each is to go
            vars(replay).update(_placements_again=(self._placements, self.__dict__.get("_compiler")), _placements_of=self.mobject)
        if "_turned_to" in vars(self):
            vars(replay)["_turned_again"] = [t._replace(lead=t.lead._replace(part=operand(t.lead.part))) for t in self._turned_to]
        try:
            for name, args, kwargs in self._calls:
                getattr(replay, name)(*operand(args), **{k: operand(v) for k, v in kwargs.items()})
        finally:
            PLACED_AGAIN.reset(token)
        self._views = replay._views
        self._views.builder = self
        self._ends_nodes = replay._ends_nodes
        if "_turned_to" in vars(replay):
            self._turned_to = replay._turned_to
        self._replayed = real
        if "_order" in vars(replay):
            self._order = replay._order

    def _says_anew(self) -> bool:
        """Whether its calls say other things of the film than they did at the author's line: an object the chain gives an
        opacity has a fill where it was recorded as having none, or the other way round (a `Transform` before it says,
        once its members are paired), or it puts back what an earlier play drew as another object."""
        if "_placements" in vars(self):
            from . import pose

            if pose.unlike_its_node(self):
                return True
        return any(v.__dict__["_unfilled"] == fills(v._real, self._made_seq) for v in self._views.views.values()
                   if "_unfilled" in v.__dict__ and ("fill_opacity" not in v._paint or v.__dict__.get("_as_filled")))

    def _check(self, compiler) -> None:
        """A line's ends (`put_start_and_end_on`, `set_angle`) are read from its own points
        under its node's transform captured at the start: refused where a writer of the
        node's geometry (a warp) is not proved to come after this chain, since the points
        it moved are not where the read looks. A member's edit is taken into its owners'
        frame as it stands at the start: refused where a clip the tree proves before it
        left a node it is drawn inside at a scale of 0 (`_collapsed_owners`). A typeset's own
        paint read from its record is refused where a paint of its whole may come before
        it (`_own_paint_read_before`)."""
        self._collapsed_owners(compiler)
        self._own_paint_read_before(compiler)
        if "_placements" in vars(self):
            from . import pose

            pose.check(self, compiler)
        if "_turned_to" in vars(self):
            turn_to.check(self, compiler)
        refuse_filled_since(compiler, self, self._left_unfilled(), "`.animate.set_opacity`", chain=True)
        for node in dict.fromkeys(self._ends_nodes):
            for w in compiler.writers(node, "geometry"):
                if w is not self and not compiler.before(self, w):
                    where = f" (at {w.site[0]}:{w.site[1]})" if w.site[1] > 0 else ""
                    raise NotImplementedError(
                        f"`.animate.put_start_and_end_on` (or `set_angle`) of {self.mobjects[0]!r} reads its ends from "
                        f"its own points, and {type(w).__name__}{where} writes its geometry before it or beside it: "
                        "the ends it read are not where the line is. Write the ends' change before the geometry's")

    def _turns_in_space(self) -> list:
        from . import pose

        return [v._real for v in self._views.views.values() if any(
            op[0] == "affine" and (isinstance(op[3], tuple) or tilts(op[1])) or
            op[0] == "pose" and pose.turns_in_space(op[1]) for op in v._ops)]

    def _left_unfilled(self) -> list:
        """The handles whose fill a `set_opacity` of the chain left alone."""
        return [v._real for v in self._views.views.values()
                if v.__dict__.get("_unfilled") and "stroke_opacity" in v._paint and "fill_opacity" not in v._paint]

    def _collapsed_owners(self, compiler) -> None:
        """Refuses an edit of a member whose owners' map is singular when it starts: a node
        it is drawn inside holds a scale with a component 0 there, left by a clip the tree
        proves before this chain (`Compiler.held`), refused naming the clip that took it to 0. Through that map the edit has no
        measure in the member's coordinates (the lowering's solve would give none), where
        Manim moves the member's points wherever the owner left them. A base of 0 is the
        lowering's to refuse (`lowering._uncollapsed`); a scale that is not a number known
        at compile is not decided here."""
        from .lowering import _chain, _owner_attr
        from .membership import _is_root

        for v in self._views.views.values():
            node = v._real.node
            if not v._ops or node is None or node.parent is None \
                    or _is_root(node.parent):
                continue
            for n in _chain(node):
                self._collapsed_beside(compiler, v, n)
                held = compiler.held(n, "scale", at=self)
                if held is None or all(c != 0 for c in held):
                    continue
                # the writer that took a component from nonzero to 0, in the tree's order
                before = [w for w in compiler.writers(n, "scale") if w is not self and compiler.before(w, self)]
                snapshot = list(before)  # a list being sorted reads as empty to its key
                before.sort(key=lambda w: sum(1 for o in snapshot if o is not w and compiler.before(o, w)))
                values = [compiler.held(n, "scale", at=w) for w in before] + [held]  # at each start, then now
                culprit = None
                for w, v0, v1 in zip(before, values, values[1:]):
                    if v0 is not None and v1 is not None and any(x != 0 and y == 0 for x, y in zip(v0, v1)):
                        culprit = w  # the latest such writer: a later one may have restored and collapsed again
                by = ""
                if culprit is not None:
                    w = culprit
                    name = type(w).__name__ + (f" {w.key!r}" if w.key is not None else "")
                    by = f" by {name}" + (f" (at {w.site[0]}:{w.site[1]})" if w.site[1] > 0 else "")
                owner = getattr(n, _owner_attr(), None)
                inside = repr(owner) if owner is not None else n.type_name
                raise NotImplementedError(
                    f"`.animate` edits {v._real!r} inside {inside}, collapsed to a scale of 0{by} before it: "
                    "through that map the edit has no measure in the member's coordinates. Edit the member before "
                    "the collapse, or edit the owner")

    def _own_paint_read_before(self, compiler) -> None:
        """An undeclared typeset's own paint, as the chain read it (`_View._get_paint`), is
        Manim's parent's when the chain starts only where the timeline orders the paints of
        its whole (the writers of the nodes that draw its glyphs) as the read assumed:
        - read as set before the chain (its record, or for a paint of it alone the base its
          glyphs start from), where none is proved to come after the chain, refused: Manim's
          paint of the whole sets the parent too, so the parent holds what that one left;
        - read from what draws its glyphs at the start after a chain of the whole written
          before this one cleared its record (`_View._set_paint`), where none is proved to
          come before the chain, refused: the parent still holds what was set on it alone."""
        def by(w) -> str:
            return ("the `.animate` chain" if isinstance(w, AnimationBuilder) else type(w).__name__) \
                + (f" {w.key!r}" if w.key is not None else "") \
                + (f" at {w.site[0]}:{w.site[1]}" if w.site[1] > 0 else "")

        for v in self._views.views.values():
            read, after = v.__dict__.get("_own_read"), v.__dict__.get("_own_after_whole")
            if not read and not after:
                continue
            real = v._real
            nodes = {id(n): n for n in (real.node, *real._paint_nodes())}

            def writers(name):
                return [w for n in nodes.values() for w in compiler.writers(n, name) if w is not self]

            # Read as before the timeline: refused where a paint of the whole is not proved after the chain.
            stale = {}  # name -> the writers not proved after the chain
            for name in sorted(read or ()):
                ws = [w for w in writers(name) if not compiler.before(self, w)]
                if ws:
                    stale[name] = ws
            if stale:
                beside = list({id(w): w for ws in stale.values() for w in ws if not compiler.before(w, self)}
                              .values())
                first = [n for n, ws in stale.items() if all(compiler.before(w, self) for w in ws)]
                raise NotImplementedError(
                    f"`.animate` reads the own {_and(stale)} of {real!r} as before the timeline (set on it alone, "
                    "`family=False`, or what its glyphs start from), and the paint of its whole is written "
                    + "; ".join(f"{'before' if compiler.before(w, self) else 'beside'} the chain ({n}, by {by(w)})"
                                for n, ws in stale.items() for w in ws[:1])
                    + ": Manim's paint of the whole sets the parent too, so the value read is not the one it holds "
                    "when the chain starts, and its own paint is kept as a number, which cannot hold that one. "
                    + self._own_paint_remedy(real, first, beside, by, play_first=True))
            # Read as its whole is painted, after a chain of the whole written earlier cleared its record:
            # refused where none is proved to come before the chain (the clearing one is not known).
            cleared = [n for n in sorted(after or ()) if not any(compiler.before(w, self) for w in writers(n))]
            if cleared:
                beside = list({id(w): w for n in cleared for w in writers(n) if not compiler.before(self, w)}
                              .values())
                raise NotImplementedError(
                    f"`.animate` reads the {_and(cleared)} of {real!r} as its whole is painted when the chain "
                    f"starts, since a chain of the whole written before this one replaced what was set on it alone "
                    "(`family=False`); the timeline does not play that chain before this one, so the parent may "
                    "still hold the value set on it alone. "
                    + self._own_paint_remedy(real, cleared if not beside else [], beside, by, play_first=False))

    def _own_paint_remedy(self, real, names, beside, by, *, play_first: bool) -> str:
        """The remedy, applied as written, for an order refusal of `real`'s own paint: the
        writers `beside` the chain ordered (this chain first where it read the record, else
        theirs first), and `names` set in the chain as constants; a typeset the chain does
        not edit (read through an argument) is given its value instead."""
        if real is not self.mobjects[0]:
            return (f"Pass the chain the value itself instead of reading it from {real!r} (for "
                    "`match_color(x)`, `set_color(<a colour>)`; for `match_style(x)`, the style's values)")
        parts = []
        if beside:
            who = " and ".join(by(w) for w in beside)
            parts.append(f"play this chain before {who} (in a Sequential)" if play_first else
                         f"play {who} before this chain (in a Sequential)")
        if names:
            parts.append(_own_remedy(names, lead="set"))
        text = ", and ".join(parts)
        return text[0].upper() + text[1:]

    def _collapsed_beside(self, compiler, v, n) -> None:
        """Refuses an edit of a member beside a clip on the scale of `n` (a node it is drawn
        inside) that starts or ends at 0 (one end known is enough) or changes sign (both
        known): the solve places the edit's start, where its owners' map is read, and the
        compile cannot prove that map invertible there. Manim gives no picture to keep:
        both animations write the member's points, the later in the group winning each
        frame, and the owner's finish undoes the member's move. Ends not known at compile
        with no known 0, or a rate that overshoots through 0, are not decided here."""
        from .lowering import _owner_attr

        for by, start, end in compiler.beside(n, "scale", at=self):
            zero = any(x is not None and any(c == 0 for c in x) for x in (start, end))  # one known end is enough
            flips = start is not None and end is not None and any((a < 0) != (b < 0)
                                                                  for a, b in zip(start, end, strict=True))
            if not (zero or flips):
                continue
            names = ", ".join(type(w).__name__ + (f" {w.key!r}" if w.key is not None else "")
                              + (f" (at {w.site[0]}:{w.site[1]})" if w.site[1] > 0 else "") for w in by)
            owner = getattr(n, _owner_attr(), None)
            inside = repr(owner) if owner is not None else n.type_name
            raise NotImplementedError(
                f"`.animate` edits {v._real!r} inside {inside}, and a clip beside it may collapse it to a scale of "
                f"0: {names} takes its scale from {_fmt(start)} to {_fmt(end)}. Through a map of scale 0 the edit "
                "has no measure in the member's coordinates, and the timeline does not order the edit's start "
                "against that instant. Edit the member before or after that clip (in a Sequential), or edit the "
                "owner")

    # -- Manim's builder -----------------------------------------------------------------
    def __call__(self, **kwargs) -> AnimationBuilder:
        if self._sealed:
            raise ValueError("Animation arguments must be passed before accessing methods and can only be passed once")
        self._sealed = True
        for k in kwargs:
            if k in ("path_func", "path_arc_centers"):
                from palladion.expr import call_site

                raise AnimateArgumentRefused(
                    "MANIM_FORM_UNSUPPORTED",
                    f".animate({k}=...): a {k} is Python run per point and frame (Manim's path_along_circles for "
                    "path_arc_centers); `.animate` moves the points straight or along an arc: give "
                    "`.animate(path_arc=angle)`", *call_site())
            if k not in ANIMATION_ARGS and k not in ("path_arc", "path_arc_axis"):
                raise TypeError(f".animate({k}=...): `.animate(...)` takes {', '.join(ANIMATION_ARGS)}, path_arc and "
                                f"path_arc_axis; {k} belongs to another animation: write that animation instead")
        # Manim's builder sets each argument on the built Transform in keyword order, and only
        # `path_arc`'s setter makes the path, from the axis set by then (`_AnimationBuilder.build`,
        # mobject.py; `Transform.path_arc`, transform.py, 0.20.1): an axis given after the arc
        # bends nothing, and one given alone leaves the path straight.
        axis = C.OUT
        for k, v in kwargs.items():
            if k == "path_arc_axis":
                axis = v
            elif k == "path_arc":
                self._path_arc = _path_arc(v, axis)
        if "run_time" in kwargs:
            self.length = _length(kwargs["run_time"], ".animate.run_time")
        if "rate_func" in kwargs:
            self.rate_func = kwargs["rate_func"]
        if "lag_ratio" in kwargs:
            self.lag_ratio = kwargs["lag_ratio"]
        if "key" in kwargs:
            self.key = kwargs["key"]
        if "suspend_mobject_updating" in kwargs:  # Manim's builder sets each argument on the animation it builds
            self.suspend_mobject_updating = kwargs["suspend_mobject_updating"]
        return self

    def __getattr__(self, name: str):
        if name.startswith("_") and name not in IN_PLACE and name != "_paint_each" or "_views" not in self.__dict__:
            raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}", name=name, obj=self)
        real = self.mobjects[0]
        if name in POINTWISE_FORMS:  # a map of the points: an animation of its own (`_refuse_pointwise`)
            def pointwise(*args, **kwargs):
                self._refuse_pointwise(name, args)

            return pointwise
        layout = getattr(real, "_layout_method", None)
        if layout is not None and layout(name):
            def pose(*args, **kwargs):
                self._guard_recording(name)
                if self.lag_ratio:
                    raise NotImplementedError(
                        f"`.animate(lag_ratio={self.lag_ratio:g}).{name}(...)` on {real!r}: a layout moves all its items to "
                        "their new places together, so a lag starts nothing later; give it none")
                self._pose_members(name, args, kwargs)  # asks presence first: a refusal records nothing
                args, kwargs = _recorded(args), _recorded(kwargs)  # the values of this call, not the author's objects
                self._layout_calls.append((name, args, kwargs))
                self._calls.append((name, args, kwargs))
                _named((*args, *kwargs.values()))
                return self

            self._sealed = True
            return pose
        if name in FAMILY_METHODS:
            raise _membership(real, name)
        if name == "place" and not hasattr(type(real), name):
            raise AttributeError(f"`.animate.place(...)` of {real!r}: in motion `area.place(mob)` is "
                                 "`mob.animate.place_in(area)`", name=name, obj=self)
        subject = real
        if self.lag_ratio:  # what the lag goes over (`lag.lag_units`), taken once: the family as Manim's
            # target copy has it; an equation's glyphs are not declared for a chain that does not stagger
            if "_order" not in self.__dict__:
                self._order = [m for m in lag_units(real) if is_typeset(m) or not (m._owns_members() and m._carries())]
            if is_typeset(real) and (name in NODE_ONLY or name == "set"):  # the letters move one after another, as their collection
                if "_letters" not in self.__dict__:
                    from .collection import VGroup

                    self._letters = VGroup(*self._order)
                subject = self._letters
        method = getattr(self._views.view(subject), name)  # AttributeError, as Manim's getattr on the target
        if not callable(method):
            raise TypeError(f"`.animate.{name}`: {name} of {type(real).__name__} is not a method: call one of its "
                            "methods")

        def update(*args, **kwargs):
            self._guard_recording(name)
            # The call's intent, before the method enumerates the members it has now: an edit
            # of the family unless it is known to act on the handle's own node.
            strokes = name == "scale" and (kwargs.get("scale_stroke") or (len(args) > 1 and args[1]))
            if (name not in NODE_ONLY or strokes) and kwargs.get("family", True):
                self._edits_family = True
            args, kwargs = _recorded(args), _recorded(kwargs)  # the values of this call, for a replay (`_replay_views`)
            method(*[self._views.viewed(a) for a in args], **{k: self._views.viewed(v) for k, v in kwargs.items()})
            self._calls.append((name, args, kwargs))
            _named((*args, *kwargs.values()))  # what the chain reads is named, as its subject is (`edits`)
            return self

        self._sealed = True
        update.__code__ = update.__code__.replace(co_name=name)  # read as the author's method (`_caller_name`)
        return update

    def become(self, mobject, match_height: bool = False, match_width: bool = False, match_depth: bool = False,
               match_center: bool = False, stretch: bool = False):
        """Turns it into the shape, the paint and the place of `mobject`, which stays what it is: `Transform(mob, mobject)`. With
        `match_center=True` it changes where it stands, wherever it goes meanwhile; `match_height=True`, `match_width=True` and
        `stretch=True` keep its size. It is an animation by itself: what else moves or paints it stands beside it in the play."""
        from .at_line import becoming

        self._guard_recording("become")
        if self._calls:
            raise NotImplementedError(f"`.animate.{self._calls[0][0]}(...).become(...)`: a change of shape is an animation by "
                                      f"itself. Write the two side by side, `scene.play(mob.animate.{self._calls[0][0]}(...), "
                                      "mob.animate.become(other))`: they go together")
        item, _ = becoming(self.mobjects[0], mobject, match_height, match_width, match_depth, match_center, stretch,
                           rate_func=self.rate_func, lag_ratio=self.lag_ratio, path_arc=self._path_arc or 0, key=self.key,
                           suspend_mobject_updating=vars(self).get("suspend_mobject_updating"))
        item.length = self.length
        vars(item).update({k: v for k, v in vars(self).items() if k in ("_at", "_until", "_delay", "_waits")}, _of_a_chain=True,
                          _stays_there=bool(match_center))
        return item

    def _refuse_pointwise(self, name: str, args) -> None:
        """Manim's `.animate.apply_function(f)` (and `apply_complex_function`) moves each point of
        the target copy's family straight to its image under the subject's own `apply_function`
        (a `_MethodAnimation`, a `Transform`), which is what `ApplyPointwiseFunction(f, mob)`
        (`ApplyComplexFunction`) does through `ApplyMethod`: the same animation, with the
        builder's arguments. Here a map of the points is a warp, that animation's, not a change
        of a node's transform: refused at the author's line, naming it with these arguments."""
        from palladion.expr import call_site

        cls = POINTWISE_FORMS[name]
        given = _builder_args(self)
        before = [c[0] for c in self._calls]
        rest = (f"; the chain's calls before it (`{'`, `'.join(before)}`) are an `.animate` of their own before that"
                if before else "")
        file, line = call_site()
        raise AnimatePointwiseRefused(
            "MANIM_FORM_UNSUPPORTED",
            f"`.animate.{name}(f)` of {self.mobjects[0]!r}: Manim moves each point straight to its image under `f`, "
            "which is a map of the points, not a change of a node's transform. Write "
            f"`{cls}(f, mob, {', '.join(given)})` in its place, which moves them as Manim's `.animate` does (mob being "
            f"{self.mobjects[0]!r}{_rate_note(given)}){rest}", file, line)

    def _pose_members(self, name: str, args, kwargs) -> None:
        """The container's view takes the members a posed call brings in or takes out, so
        a later call of the chain reaches them, as Manim's target copy holds them."""
        ins, outs = self.mobjects[0]._layout_presence(name, args, kwargs)
        v = self._views.view(self.mobjects[0])
        members = [m for m in v.__dict__["_submobjects"] if not any(m._real is o for o in outs)]
        members += [self._views.view(h) for h in ins if not any(m._real is h for m in members)]
        v._set_member_views(members)
        for m in members:  # the chain's own ownership edges, for a member's box read (`_owner_views`)
            held = self._views.adopted_by.setdefault(id(m), [])
            if not any(c is v for c in held):
                held.append(v)

    # -- presence and the layout seam (V8) ---------------------------------------------------
    def _presence(self) -> tuple[list, list]:
        real = self.mobjects[0]
        last: dict[int, tuple] = {}  # each handle's last call in chain order wins: (handle, joins)
        for name, args, kwargs in self._layout_calls:
            i, o = real._layout_presence(name, args, kwargs)
            for h in o:
                last.pop(id(h), None)
                last[id(h)] = (h, False)
            for h in i:
                last.pop(id(h), None)
                last[id(h)] = (h, True)
        return [h for h, joins in last.values() if joins], [h for h, joins in last.values() if not joins]

    def _copy_tree(self, made: dict):
        """A copy with the same values and its own recorded edits: each view copied with
        what it recorded (operations, paints, values), its references to the chain's other
        views mapped to their copies, so an edit of the copy leaves this one, and a later
        change of an argument the author passed reaches neither."""
        new = super()._copy_tree(made)
        new._ends_nodes = list(self._ends_nodes)  # its own record: an edit of the copy leaves this one's
        old = self._views
        vs = _Views(captured=old.captured, builder=new)
        fresh = {id(v): object.__new__(type(v)) for v in old.views.values()}

        def remap(x):
            if isinstance(x, _View) and id(x) in fresh:
                return fresh[id(x)]
            if type(x) is list:
                return [remap(y) for y in x]
            if type(x) is tuple:
                return tuple(remap(y) for y in x)
            if type(x) is dict:
                return {k: remap(y) for k, y in x.items()}
            if type(x) is set:
                return set(x)
            return x

        for key, v in old.views.items():
            nv = fresh[id(v)]
            nv.__dict__.update({k: vs if k == "_vs" else remap(val) for k, val in v.__dict__.items()
                                if k != "_members_view"})  # the copy binds its own list when read
            vs.views[key] = nv
        new.__dict__.update(_views=vs, _calls=list(self._calls), _layout_calls=list(self._layout_calls),
                            _adopted=None)
        if "_order" in self.__dict__:
            new.__dict__["_order"] = list(self._order)
        new.__dict__.pop("_members_before", None)
        new.__dict__.pop("_layout_undo", None)
        return new

    def _changes_members(self) -> bool:
        """Whether a posed call of this chain brings members into its container or takes
        some out (V8's `_layout_presence`)."""
        ins, outs = self._presence()
        return bool(ins or outs)

    def _edits_members_of(self, container) -> bool:
        """Whether this chain, on `container` or a family holding it, edits a member of
        `container` (at any depth): a call meant for the family (any but NODE_ONLY's and
        `family=False`'s, whatever members it reached), or an edit recorded on a member.
        Manim's target copy would apply it to the members the container has when the
        chain's statement runs."""
        if not any(h is container for h in self.mobjects[0].get_family()):
            return False
        if self._edits_family:  # an edit meant for the family, whatever members it reached as it was
            return True
        below = {id(h) for h in container.get_family() if h is not container}
        return any(id(v._real) in below and (v._ops or v._paint or v._values) for v in self._views.views.values())

    def introduces_at_end(self):
        return [(h, None) for h in self._presence()[0]]

    def removes(self):
        return self._presence()[1]

    def _handles(self) -> list:
        real = self.mobjects[0]
        named = [a for _, args, kwargs in self._calls for a in (*args, *kwargs.values())]
        flat = []
        for a in named:
            flat.extend(a if isinstance(a, (list, tuple)) else [a])
        return [real] + [a for a in flat if isinstance(a, Mobject) and a is not real]

    def _adopt(self, on_scene=frozenset()) -> None:
        """At the hand-over, before membership settles: a layout container takes the
        members its posed calls name, for the whole scene (V8). Done once it succeeds; a
        hook that fails leaves the container's members as they were, and is asked again
        next time. What it brought in is structure, not presence: those handles are on
        screen from the pose (`_presence`), not from frame 0. What the scene has on screen
        (`on_scene`, ids of the handles `scene.add` put there) is refused: it would stand in
        its slot from the first frame."""
        if not self._layout_calls or self._adopted is not None:
            return
        from .membership import reachable

        real = self.mobjects[0]
        before, members = reachable([real]), list(real.submobjects)
        try:
            undo = real._layout_adopt(list(self._layout_calls))
        except BaseException:
            real._set_members(members)
            raise
        seen = {id(h) for h in before}
        self._adopted = [h for h in reachable([real]) if id(h) not in seen and h.node is not None]
        self._members_before = members
        self._layout_undo = undo  # this adoption's own undo of what it wrote on the items, or None
        if shown := next((h for h in self._presence()[0] if id(h) not in seen and any(
                m.node is not None and id(m) in on_scene for m in reachable([h]))), None):
            from palladion.timeline.facts import refuse_join

            self._unadopt()
            refuse_join(real, shown, self)

    def _unadopt(self) -> None:
        """Undoes this hand-over's adoption (the compile after it failed): the container's
        members as they were, then the undo the adoption returned (what it wrote on the
        items), to be adopted again next time."""
        if self._adopted is None:
            return
        self.mobjects[0]._set_members(self.__dict__.pop("_members_before"))
        self._adopted = None
        undo = self.__dict__.pop("_layout_undo", None)
        if undo is not None:
            undo()

    def _structural(self) -> list:
        """The handles the hand-over attached as structure, not as authored presence."""
        return list(self._adopted or ())

    def _groupable(self) -> bool:
        return not self._layout_calls

    def _said(self) -> list:
        return [(what, v._real, value) for v in self._views.views.values()
                for what, value in v.__dict__.get("_says", {}).items()]

    def _writes_own_clips(self) -> bool:
        return bool(self._said())  # what it says has a moment of its own, also in a lagged group

    def emit(self, compiler, interval) -> None:
        if self._layout_calls:
            self.mobjects[0]._layout_pose(list(self._layout_calls), interval=interval, rate_func=self.rate_func,
                                          site=self.site, scene=compiler.core)
        super().emit(compiler, interval)

    # -- the changes (AD7) -------------------------------------------------------------------
    def _local_translation(self, node) -> bool:
        return id(node) in self._local_placements

    def changes(self) -> list[Change]:
        # Intent survives lowering: a scale or turn about the subject's own
        # box is local. A shift, endpoint edit or fixed pivot in the same
        # chain makes the resulting translation a position in its own right.
        from palladion.timeline.animation import moved

        self._local_placements = set()
        ordered = self.__dict__.get("_order", [])
        count, place = len(ordered), lag_index(ordered)
        out: list[Change] = []
        painted = []  # (view, its index): views whose paint may be drawn by other nodes
        for h in self._chain_order():
            v = self._views.views[id(h)]
            if self.lag_ratio and count > 1 and v._ops and h._owns_members() and h._carries() \
                    and id(h) not in place and any(id(m) in place for m in h.get_family()):
                raise NotImplementedError(f"`.animate(lag_ratio=...)` staggers the members of {h!r}, whose node carries "
                                          "them as one: one transform cannot stagger what it carries; animate it "
                                          "without a lag_ratio, or stagger animations of its own members")
            index = place.get(id(h), 0)
            out.extend(v._changes(self, index, count))
            if v._ops and not v.__dict__.get("_fixed_pivot") and all(op[0] == "affine" for op in v._ops):
                self._local_placements.add(id(h.node))
            if v._paint:
                painted.append((v, index))
        # A handle's paint drawn by other nodes (an equation declared at the hand-over draws
        # with its glyph nodes): written on each of them that no view of the chain writes.
        written = {(id(c.node), c.prop) for c in out}
        for v, index in painted:
            own = v._real.node
            for n in v._real._paint_nodes():
                if n is not own:
                    out.extend(c for c in v._paint_changes(self, index, count, n)
                               if (id(n), c.prop) not in written
                               and ("stroke_opacity" if c.prop == "fill_opacity" and v.__dict__.get("_as_filled")
                                    else c.prop) in v._drawn_whole)
        if (own := getattr(self.mobjects[0], "_recorded", None)) is not None:  # one that knows better how its values go
            out = own(self, out)
        self._moved = moved(out)
        return out

    def _chain_order(self) -> list:
        """The handles whose views recorded edits, the family's order first."""
        real = self.__dict__.get("_replayed", self.mobjects[0])
        family = real.get_family()
        seen = {id(h) for h in family}
        views = self._views.views
        rest = [v._real for k, v in views.items() if k not in seen]
        return [h for h in family if id(h) in views] + rest

    def __repr__(self) -> str:
        chain = ".".join(f"{n}(...)" for n, _, _ in self._calls) or "(nothing)"
        return f"<{self.mobjects[0]!r}.animate.{chain}>"


def _recorded(x):
    """A call's argument as it is when the call is made: lists, tuples, dicts, sets and arrays
    copied (the author may change them later, as Manim's own methods copy what they are
    given), a handle and an expression kept as themselves (a replay finds a handle by
    identity, and an expression is the value it traces)."""
    if isinstance(x, (Mobject, X.Expr, Lin)):
        return x
    if isinstance(x, np.ndarray):
        return x.copy()
    if type(x) in (tuple, set, frozenset):
        return type(x)(_recorded(y) for y in x)
    if isinstance(x, Sequence) and not isinstance(x, (str, bytes, tuple)):
        return [_recorded(y) for y in x]
    if isinstance(x, dict):
        return {k: _recorded(y) for k, y in x.items()}
    if isinstance(x, tuple) and hasattr(x, "_make"):  # a named tuple
        return type(x)._make(_recorded(y) for y in x)
    return x


def _members_as_they_stand(h) -> list:
    """`h`'s members as its target copy holds them now (`membership.members_now`): an
    equation's glyphs are not declared, nor a selection resolved, for a chain on it (that
    would ask a provider at the author's line)."""
    return members_now(h)


def _family_ids(real) -> set:
    """The ids of `real`'s family as it stands, with what is taken with each (a lazy
    equation's parts): the handles a view's private attributes hold as views."""
    family, stack = set(), [real]
    while stack:
        h = stack.pop()
        if id(h) not in family:
            family.add(id(h))
            stack.extend(_members_as_they_stand(h))
            stack.extend(h._taken_with())
    return family


def _declares_on_demand(real) -> bool:
    return type(real)._resolve_for_view is not Mobject._resolve_for_view


def _membership(real, name: str, via: str = ".animate") -> Exception:
    line = "before the first play" if real._owns_members() else "on a line between two plays"
    how = f"write `x.{name}({'y' if name == 'remove' else '...'})` {line}"
    if name in ("add", "insert", "add_to_back", "add_background_rectangle"):
        how += ", or bring the new object on with `FadeIn(y)`"
    elif name == "remove":
        how += ", or take it off screen with `FadeOut(y)`"
    return TypeError(f"`{via}.{name}(...)` on {real!r} changes its members, which is not a value that moves: {how}"
                     " (a layout container animates its members' slots; a plain collection has none)")


# -- views --------------------------------------------------------------------------------------
@dataclass(frozen=True)
class _StyleRead:
    """An undrawn opacity at the start of an edit. No node or clip."""
    handle: object
    name: str


@dataclass(frozen=True, eq=False, repr=False)
class RoleBox(ReadTarget):
    """A handle's live box, distinct from a raw read of its authored node.

    The role participates in expression interning, never in the package.
    """

    role: object = None
    attachment: bool = False
    epoch: int = 0  # how often the script had changed the role's members (`timeline.regroup`) when it was read
    by: int | None = None  # `_made_seq` of the edit that finds it as it begins
    holds: object = None  # a group that this box is of a part of, whose drawings beside its parts are read with it (`shapes._Drawings`)

    def _key(self):
        return (*super()._key(), id(self.role), self.attachment, self.epoch, self.by, id(self.holds))

    @property
    def group(self):
        """The role, with the members it had when it was read."""
        stood = vars(self.role).get("_stood", ())
        return stood[self.epoch] if self.epoch < len(stood) else self.role


FLOWS = [False]  # whether this process has made a `Flow`: until then nothing is searched for one


class _Views:
    """The views of one `.animate` chain (reads captured when it starts, edits recorded)
    or of `mob.live` (reads of the engine's state at each instant, no edits): one view
    per handle, so a chain's edits accumulate and a family's views are each other's."""

    _CLASSES: dict[tuple, type] = {}

    def __init__(self, *, captured: bool, builder: AnimationBuilder | None = None):
        self.captured, self.builder = captured, builder
        self.attachment = False
        self.views: dict[int, object] = {}
        self.turning: list = []  # the signed angle of a rotate being recorded
        self.reading_ends = False  # a line's ends being read for `put_start_and_end_on` (`_View._captured_ends`)
        self.reading_points = None  # a live read of constant geometry in progress (`constant_points.serve`)
        self.adopted_by: dict[int, list] = {}  # id(member view) -> container views a pose of the chain adds it to

    def view(self, handle):
        v = self.views.get(id(handle))
        if v is None:
            v = self._make(handle)
        return v

    def fills(self, real) -> bool:
        """Whether `real` has a fill for what these views record (`_View._fills`)."""
        return fills(real, getattr(self.builder, "_made_seq", None))

    def says_fill(self, real, filled: bool, *, shown: bool) -> None:
        """What these views record gives `real` a fill or takes it; `shown`: writes the one it has. Kept at
        the chain's line, for the lines after it (`fills`) and the updaters that run after it
        (`animation.fill_spans`)."""
        line = getattr(self.builder, "_made_seq", None)
        if line is not None and not (shown and real._made_filled() and not real.__dict__.get("_fill_said")):
            say_fill(real, line, filled)

    def viewed(self, arg):
        """An argument as a method of a view takes it: a handle (or a list of them) as its view."""
        if isinstance(arg, Mobject) and not isinstance(arg, _View):
            return self.view(arg)
        if isinstance(arg, (list, tuple)) and any(isinstance(a, Mobject) for a in arg):
            items = [self.viewed(a) for a in arg]
            if type(arg) in (list, tuple):
                return type(arg)(items)
            if hasattr(arg, "_make"):  # a named tuple
                return type(arg)._make(items)
            return items if isinstance(arg, list) else tuple(items)  # a subclass (a handle's bound members): plain
        return arg

    def _make(self, real):
        key = (type(real), self.builder is None)
        cls = self._CLASSES.get(key)
        if cls is None:
            base = _View if self.builder is not None else _LiveView
            cls = type(f"{type(real).__name__}{base.__name__}", (base, type(real)), {})
            self._CLASSES[key] = cls
        v = object.__new__(cls)
        d = dict(real.__dict__)
        d.pop("_taken_by", None)
        d.pop("_members_view", None)  # the real handle's bound list: the view binds its own when read
        d.pop("_unfilled", None)  # asked of the real one, at the chain's line (`_View._fills`)
        for k in ("_style", "_background"):
            if k in d:
                d[k] = dict(d[k])
        v.__dict__.update(d)
        v.__dict__.update(_vs=self, _real=real, _ops=[], _paint={}, _values={}, _turned=False, _drawn_whole=set(),
                          _own_written=set(), _own_read=set(), _own_after_whole=set())  # `_View._get_paint`
        if self.builder is None:  # read-only (`.live`, `at_start`): whatever path would record an edit refuses
            v.__dict__.update(_ops=_Refusing(v), _paint=_RefusingDict(v), _values=_RefusingDict(v))
        self.views[id(real)] = v
        members = _members_as_they_stand(real)
        v.__dict__.update(_submobjects=[self.view(m) for m in members], _members_seen=tuple(map(id, members)),
                          _on_demand=_declares_on_demand(real))
        self._bind(v, real, d, {})
        self._seal(v)
        return v

    def _seal(self, v) -> None:
        """A read-only view's style and background stroke as it reads them, in records that
        refuse any write (`set_background_stroke` writes there, not through `_set_paint`)."""
        if self.builder is not None:
            return
        for k in ("_style", "_background"):
            if k in v.__dict__ and not isinstance(v.__dict__[k], _RefusingDict):
                v.__dict__[k] = _RefusingDict(v, v.__dict__[k])

    def _bind(self, v, real, d: dict, made: dict) -> None:
        """The view's attributes from the real handle's `d`, each handle in them as its
        view (named, nested and keyed members, `self.icon`, VDict's), but those unchanged
        since `made` (what the view last copied)."""
        family, mine = None, v.__dict__
        for k, val in d.items():
            if type(val) in _HOLDS_NOTHING:
                if mine.get(k, v) is not val and k not in VIEW_BOOKKEEPING and (k not in made or made[k] is not val):
                    mine[k] = val
            elif k not in VIEW_BOOKKEEPING and (k not in made or made[k] is not val):
                if family is None and k.startswith("_"):
                    family = _family_ids(real)
                mine[k] = self._rebound(val, family if k.startswith("_") else None)
        mine["_made_from"] = dict(real.__dict__)

    def _catch_up(self, v) -> None:
        """A view of a handle whose members are declared on demand, after the real one
        declared them (by the chain or by anything else): its members are the views of
        the real one's as they now stand, and what the declaration set is bound again."""
        real = v._real
        members = _members_as_they_stand(real)
        made = v.__dict__["_made_from"]
        if tuple(map(id, members)) == v.__dict__["_members_seen"] and len(made) == len(real.__dict__) and all(
                made.get(k, v) is val for k, val in real.__dict__.items()):  # nothing declared since (a part
            return  # with no glyph changes only what it knows)
        v._set_member_views([self.view(m) for m in members])
        v.__dict__["_members_seen"] = tuple(map(id, members))
        self._bind(v, real, dict(real.__dict__), v.__dict__["_made_from"])
        self._seal(v)
        for h in real._taken_with():  # views made of its parts before it declared: what it set on them
            w = self.views.get(id(h))
            if w is not None and w is not v and w.__dict__.get("_on_demand"):
                self._catch_up(w)
        # The paint this chain recorded on it while it drew itself is what the nodes that draw
        # it now start from in this chain (`set_color(RED).fade_to(BLUE, 0.5)` blends from red).
        drawn = {id(n) for n in real._paint_nodes()}
        whole = {k: val for k, val in v._paint.items() if k in v._drawn_whole}
        for w in list(self.views.values()):  # made now, or before it declared (a read of a glyph)
            if whole and id(w._real.node) in drawn:
                for k, val in whole.items():
                    w._paint.setdefault(k, val)

    def _rebound(self, val, only):
        """An attribute's value with each handle in it as its view, through mappings,
        sequences and sets at any depth (subclasses rebuilt as their own type), so a method
        of the view never reaches a real member: every handle in a public attribute, a
        family member's (`only`, ids) in a private one. A container that holds such a
        handle and cannot be rebuilt is refused before the method runs."""
        kind = type(val)
        if kind in _HOLDS_NOTHING:
            return val
        Mobject = _mobject()
        if isinstance(val, Mobject):
            return val if isinstance(val, _View) or (only is not None and id(val) not in only) else self.view(val)
        if kind not in _HOLDERS and (isinstance(val, (str, bytes, bytearray))
                                     or not isinstance(val, (Mapping, Sequence, Set))):
            return val
        if kind is dict or isinstance(val, Mapping):
            items = [(k, self._rebound(x, only)) for k, x in val.items()]
            changed = any(x is not val[k] for k, x in items)
        else:
            items = [self._rebound(x, only) for x in val]
            changed = any(a is not b for a, b in zip(items, val, strict=True))
        try:
            if type(val) in (dict, list, tuple, set, frozenset):
                return type(val)(items)
            if isinstance(val, MutableMapping):
                new = copy.copy(val)
                for k, x in items:
                    new[k] = x
                return new
            if isinstance(val, MutableSequence):
                new = copy.copy(val)
                new[:] = items
                return new
            if isinstance(val, tuple) and hasattr(val, "_make"):
                return val._make(items)
            new = type(val)(items)
            got = list(new.items()) if isinstance(val, Mapping) else list(new)
            if len(got) != len(items) or any((a[1] is not b[1]) if isinstance(val, Mapping) else (a is not b)
                                             for a, b in zip(got, items, strict=False)):
                raise TypeError("its constructor does not take its items")
            return new
        except Exception as e:
            if not changed:
                return val
            raise NotImplementedError(f"`.animate` on a handle whose attribute holds its members in a "
                                      f"{type(val).__name__}, which the chain cannot rebuild with its views ({e}): "
                                      "keep the members in a list, tuple or dict (or a subclass the chain can "
                                      "copy)") from e

@functools.cache
def _mobject() -> type:
    from .handle import Mobject  # which imports this module

    return Mobject


class _View:
    """A handle as it is when the animation starts, whose edits are recorded."""

    _IS_VIEW = True  # `handle.is_view`

    # -- members -------------------------------------------------------------------------------
    @property
    def _submobjects(self) -> list:
        """The member views, as the real handle's members stand: a lazy one (a selection)
        resolves when its members are first read, so a view never reaches a real member
        through a class's own resolving `_submobjects`."""
        d = self.__dict__
        real = d["_real"]
        if real.__dict__.get("_lazy"):
            from .handle import settling

            with settling():
                real._resolve_for_view()
        if d["_on_demand"]:
            d["_vs"]._catch_up(self)
        return d["_submobjects"]

    @_submobjects.setter
    def _submobjects(self, members) -> None:
        self._set_member_views(members)

    def _set_member_views(self, members: list) -> None:
        """Every change of the view's members: the list `submobjects` bound to this view
        (the kernel's `_Members`, made when first read) reads them too."""
        d = self.__dict__
        d["_submobjects"] = members
        bound = d.get("_members_view")
        if bound is not None and bound._handle is self:
            list.__setitem__(bound, slice(None), members)

    def _resolve_for_view(self) -> None:
        """The real handle declares what the view's members need (`Mobject._resolve_for_view`),
        and the view follows."""
        from .handle import settling

        with settling():
            self._real._resolve_for_view()
        self._vs._catch_up(self)

    # -- what reads see ----------------------------------------------------------------------
    def _carriers(self, reads: bool = False, anchors: bool = True) -> list:
        # a view reads boxes of what its edits reach (`_boxes`), not a handle's `_base_box`
        return [self._vs.view(m) for m in self._real._carriers()]

    def _base_box(self, which: str):
        """None: a view reads its own way (`.live` the engine's geometry), never the
        handle's base box, and a point read it cannot follow keeps its refusal."""
        return None

    def _gives_boxes(self) -> bool:
        return False

    def _carries(self) -> bool:
        return self._real._carries()

    def _has_own_points(self) -> bool:
        return self._real._has_own_points()

    def _geometry_children(self) -> list:
        return [self._vs.view(m) for m in self._real._geometry_children()]

    def get_num_points(self) -> int:
        return self._real.get_num_points()

    def _point_groups(self, anchors: bool) -> list:
        if self._vs.builder is None:  # `mob.live`
            raise NotImplementedError(f"{_caller_name()} of {self._real!r}.live reads its points as the engine has "
                                      "them at each instant, and the engine reads a node's box, not its points: read "
                                      "the box (get_center, get_critical_point, width); a group's box is its members' "
                                      "(`VGroup(a.live, b.live)` or `VGroup(a, b).live`)")
        raise NotImplementedError(f"{_caller_name()} under `.animate` reads the points of {self._real!r} as they are "
                                  "when the animation starts: the engine reads their box, not the points; write it "
                                  "as an animation of its own (V5) or read the box (get_center, get_critical_point, "
                                  "width)")

    def _view(self):
        raise NotImplementedError(f"{_caller_name()} under `.animate` reads or edits the control points of "
                                  f"{self._real!r}: a change of the points is a warp (C3 AD8): write it with V5's "
                                  "warp animations")

    _live = False  # a path's node may turn it by a value; its view reads what the engine has, or refuses

    # A path's points and the translation beside them are written only by an edit of the
    # points, refused on a view before the shared node is touched (the path's setters
    # clear the node's transform before they lower the points).
    def _refuse_points(self, *_args) -> None:
        self._view()

    @property
    def _points(self):
        if CP.servable(self):  # a live read of constant geometry: its own points, which `_world` carries
            return CP.local(self)
        return self._view()

    @_points.setter
    def _points(self, value) -> None:
        self._refuse_points()

    @property
    def _T(self):
        return self._view()

    @_T.setter
    def _T(self, value) -> None:
        self._refuse_points()

    def _clear_transform(self) -> None:
        self._refuse_points()

    def _world(self, a):
        """A live read of constant geometry: the path's own points (`_points`) under its
        node's world transform at each instant; any other read keeps its refusal."""
        if CP.servable(self):
            return CP.mapped_rows(CP.world(self), a)
        return super()._world(a)

    def _world_point(self, p):
        if CP.servable(self):
            return CP.mapped_rows(CP.world(self), [p])[0]
        return super()._world_point(p)

    def _edits_so_far(self) -> list:
        """The chain's edits that carry this carrier's box, in the order written: its own and the moves of the
        owners it is drawn inside. Refuses those after which no box of it is known."""
        tree, h = set(), self._real
        while (o := owner_of(h)) is not None:
            tree.add(id(o))
            h = o
        ops = list(self._ops)
        for ov in self._owner_views():  # an owner's move carries what it draws; a size or turn is not a box's
            if id(ov._real) in tree and all(op[0] == "shift" for op in ov._ops):
                ops.extend(ov._ops)
            elif ov._ops:
                raise NotImplementedError(f"{_caller_name()} under `.animate` reads the box of {self._real!r} after "
                                          f"its owner {ov._real!r} was moved or sized in the same chain: write the "
                                          "move that reads the member as an animation of its own after this one, "
                                          "or read the owner's box")
        node = self._real.node
        for w in (self._vs.views.values() if node is not None and node.children else ()):
            # a member's edit changes this box by the union of what the members became
            if w is not self and w._ops and _drawn_below(w._real.node, node):
                raise NotImplementedError(f"{_caller_name()} under `.animate` reads the box of {self._real!r} after "
                                          f"its member {w._real!r} was moved or sized in the same chain: the box is "
                                          "then the union of what its members became, which this read does not "
                                          "hold; write the member's edit as an animation of its own after this one, "
                                          "or read the member's box")
        ops.sort(key=lambda op: op[-1])
        return ops

    def _line_words(self) -> tuple | None:
        return baseline.words_of(self._real)

    def _words_height(self, rise: float):
        """`Placement._words_height` as the chain has it so far: where the engine has the node, then the edits."""
        real, y, em = self._line_words()
        words = self._vs.view(real)
        ops, node, c = words._edits_so_far(), real.node, self._vs.captured
        if words._turned:
            raise NotImplementedError(f"next_to(align=\"baseline\") after a turn in one `.animate` chain of {self._real!r}: "
                                      "write the turn as an animation of its own before this one")
        at = Lin.of(add(node.read_world(13, captured=c), mul(node.read_world(5, captured=c), y + rise * em)))
        for op in ops:
            if op[0] in _ENDS:
                raise _after_ends(self)
            at = _lin_add(at, op[1][1]) if op[0] == "shift" else _lin_affine(at, fold(op[1][1, 1]), op[2][1])
        return at.value()

    def _box(self, which: str, *, role=None) -> tuple[list, list]:
        """The box (`"anchor"` or `"points"`) of this carrier's node and descendants as the
        chain has it so far: captured at the start, then the recorded edits, its own and the
        moves of the owners it is drawn inside, in the order written."""
        if (course := self._real.node.__dict__.get("course")) is not None:  # what flows along a line is where that is
            return course.box(self, which)
        ops = self._edits_so_far()
        lo, hi = self._turned_box(which, ops) if self._turned or is_cutter(self._real) else self._edited_box(which, ops, role)
        for d, middle in (self._where_followed(which) if ops else ()):
            half = mul(0.5, lin_sub(hi[d], lo[d]).value())
            lo[d], hi[d] = _lin_add(middle, mul(-1.0, half)), _lin_add(middle, half)
        return lo, hi

    def _where_followed(self, which: str) -> list:
        """`(axis, middle)` where this carrier's place follows another that the chain has moved: that takes it along, and
        no edit of its own does. Its middle is as far from that place as the chain found it."""
        node, c = self._real.node, self._vs.captured
        moved = {id(w._real.node): w for w in self._vs.views.values() if w is not self and w._ops and w._real.node is not None}
        return [] if node is None or not moved else [
            (d, Lin.of(add(by, mul(0.5, add(*(node.read_box(which, d + side, captured=c) for side in (0, 3)))))))
            for d, by in self._taken_along(node, moved, {}).items()]

    def _taken_along(self, node, moved: dict, known: dict) -> dict:
        """`{axis: by how much}` the place of `node` has gone with what it follows, as the chain's edits so far leave that:
        `moved` has the chain's views of what they moved."""
        from palladion.timeline.mapped import _apart, _numbers, _Some
        from palladion.timeline.presence import _read_targets

        if id(node) in known or node.parent is None or node.parent.parent is not None:
            return known.get(id(node), {})  # drawn inside another, it goes by that one's coordinates
        known[id(node)], c = {}, self._vs.captured

        def goes(r) -> bool:
            if r.captured or getattr(r, "channel", None) is None:
                return False
            if (w := moved.get(id(r.node))) is None:
                by = self._taken_along(r.node, moved, known)
                return r.component % 3 in by if r.channel != "world" else bool(by)
            return any(op[0] != "shift" or not _is_zero(op[1][r.component % 3]) for op in w._ops) if r.channel != "world" \
                else True

        def as_found(e):
            return X.read(replace(e.owner, captured=c)) if e.op == X.Op.Read and hasattr(e.owner, "channel") else None

        def now(e):
            """What a read is once the chain's edits so far are made."""
            if e.op != X.Op.Read or not hasattr(e.owner, "channel"):
                return None
            r, w = e.owner, moved.get(id(e.owner.node))
            found, by = X.read(replace(r, captured=c)), {} if w is not None else self._taken_along(r.node, moved, known)
            if not goes(r):
                return found
            box = r.channel in ("anchor_box", "points_box") and (r.frame is None or r.frame.parent is None)
            if not box:
                raise NotImplementedError(
                    f"{_caller_name()} under `.animate` reads the box of {self._real!r}, which goes by more than the box of "
                    "an object that the same chain has moved: write the move that reads it as an animation of its own after "
                    "this one")
            if w is None:
                return X.lift(add(found, by.get(r.component % 3, 0.0)))
            if (key := (id(w), r.channel)) not in known:
                known[key] = w._box(r.channel[:-4])
            return X.lift(known[key][r.component // 3][r.component % 3].value())

        out = {}
        for d, v in enumerate(self._goes_by(node)):
            if is_expr(v) and any(map(goes, _read_targets([v]))):
                at, was = X.replace_leaves((v,), now)[0], X.replace_leaves((v,), as_found)[0]
                if any(_apart(*(_numbers((e,), some.leaf) for e in (at, was))).any() for some in map(_Some, range(3))):
                    out[d] = less(at, node.read("translation", d, captured=c))
        known[id(node)] = out
        return out

    def _goes_by(self, node, prop: str = "translation") -> tuple:
        """What the place of `node` goes by, or its size, as the plays before this line have left that."""
        from palladion.timeline.script_state import _ValueUnknown

        from .plain_reads import line

        v, state = node.current(prop), line()
        if state is None or not any(map(is_expr, v)):
            return v
        try:
            return state.goes_by(node, prop)
        except _ValueUnknown as e:
            raise NotImplementedError(
                f"{_caller_name()} under `.animate` goes by the box of {self._real!r}, which follows another, and {e}: "
                "write the move that reads the box as a play of its own") from None

    def _edited_box(self, which: str, ops: list, role) -> tuple[list, list]:
        c, node = self._vs.captured, self._real.node
        role = self._real if role is None else role
        now = vars(self._real).get("_drawn_now")  # what it draws, where others took the place of its parts (`timeline.lens`)

        def edge(d):
            if now is not None and c:
                return lin_reduce([Lin.of(n.read_box(which, d, captured=c, drawing=own_drawing(n) if alone else None))
                                   for n, alone in now], d < 3)
            # Running views can serve a concrete edge instead of a read.
            # Only a symbolic, live edge needs a role at compile time.
            value = node.read_box(which, d, captured=c)
            if is_expr(value) and value.op == X.Op.Read:
                value = X.read(RoleBox(node, which + "_box", PropertyId.Translation, d, c,
                                       role=role, attachment=getattr(self._vs, "attachment", False),
                                       epoch=len(vars(role).get("_stood", ())),
                                       by=getattr(self._vs.builder, "_made_seq", None) if c else None))
            return Lin.of(value)

        lo = [edge(d) for d in range(3)]
        hi = [edge(d + 3) for d in range(3)]
        own = self._real._room_box() if c else None  # what fills a room of its own, by where the chain has taken it
        if own is not None:
            lo, hi = ([Lin.of(fold(node.read_world(5 * d, captured=c) * v[d] + node.read_world(12 + d, captured=c))) for d in range(3)] for v in own)
        for h in self._flows() if node.children else ():  # and the lines of what flows in it, which the engine's box goes by things of
            low, high = self._vs.view(h)._box(which)
            lo, hi = [lin_reduce([a, b], True) for a, b in zip(lo, low, strict=True)], [lin_reduce([a, b], False) for a, b in zip(hi, high, strict=True)]
        for op in ops:
            if op[0] in _ENDS:
                raise _after_ends(self)
            if op[0] == "shift":
                v = op[1]
                lo = [_lin_add(lo[d], v[d]) for d in range(3)]
                hi = [_lin_add(hi[d], v[d]) for d in range(3)]
                continue
            L, about = op[1], op[2]
            for d in range(3):
                k = fold(L[d, d])
                a, b = _lin_affine(lo[d], k, about[d]), _lin_affine(hi[d], k, about[d])
                if is_expr(k):  # the factor's sign is known only when it is read: order by it there
                    lo[d], hi[d] = (Lin.of(X.where(k >= 0, a.value(), b.value())),
                                    Lin.of(X.where(k >= 0, b.value(), a.value())))
                else:
                    lo[d], hi[d] = (a, b) if k >= 0 else (b, a)
        return lo, hi

    def _flows(self) -> list:
        """What flows along a line in what this owner draws."""
        return [] if not FLOWS[0] else [h for h in self._real.get_family() if h.node is not None and h.node is not self._real.node and "course" in h.node.__dict__]

    def _owner_views(self) -> list:
        """The chain's views of the owners above this one: by the scene's tree, and by the
        chain's own adoptions (a container's view that holds this one, `_pose_members`)."""
        out, seen, frontier = [], set(), [self]
        while frontier:
            x = frontier.pop()
            o = owner_of(x._real)
            parents = [self._vs.view(o)] if o is not None else []
            parents += [p for p in self._vs.adopted_by.get(id(x), ())
                        if any(m is x for m in p.__dict__.get("_submobjects", ()))]
            for p in parents:
                if id(p) not in seen:
                    seen.add(id(p))
                    out.append(p)
                    frontier.append(p)
        return out

    def _turned_box(self, which: str, ops: list) -> tuple[list, list]:
        """The box after a turn in the chain: the box of the turned points, never the turn
        of the box. The points are the path's own, constant in its node's coordinates,
        carried to the scene by the node's world transform captured at the start (any
        clip before may have moved it), then through the chain's edits, and reduced."""
        from .frame import turned_box

        if (solid := turned_box(self._real, ops, self._vs.captured)) is not None:
            return [Lin.of(x) for x in solid[0]], [Lin.of(x) for x in solid[1]]
        lie_flat(self._real, any(isinstance(op[3], tuple) for op in ops if op[0] == "affine"))
        paths = self._paths_drawn()
        if paths is None:
            raise NotImplementedError(
                f"{_caller_name()} after a turn in one `.animate` chain reads the box of {self._real!r} turned, and "
                "its geometry is the build's (not points Python holds): that needs the engine's read of a node's "
                "bounds under an affine map at the capture, which is not in the package yet; write the turn as an "
                "animation of its own before this one (a Succession)")
        c = self._vs.captured
        from palladion.animation._warp import captured

        pts = []
        for path in paths:
            W = [[path.node.read_world(4 * col + row, captured=c) for col in range(4)] for row in range(3)]
            own = path._local_points(which == "anchor")
            if own.dtype == object and c:  # points of values, as they are then
                own = np.array(captured([X.lift(v) for v in own.reshape(-1)]), dtype=object).reshape(own.shape)
            for p in own if own.dtype == object else own.astype(float):
                p = [fold(v) for v in p]
                x = [add(add(*(0.0 if not is_expr(v) and v == 0 else W[i][j] * v for j, v in enumerate(p[:2]))), W[i][3])
                     for i in range(3)]  # the path is planar in its node: z is the node's
                for op in ops:
                    if op[0] == "shift":
                        x = [add(x[d], op[1][d]) for d in range(3)]
                    else:
                        x = affine_vector(op[1], x, op[2])
                pts.append(x)
        lo = [lin_reduce([Lin.of(q[d]) for q in pts], True) for d in range(3)]
        hi = [lin_reduce([Lin.of(q[d]) for q in pts], False) for d in range(3)]
        return lo, hi

    def _paths_drawn(self) -> list | None:
        """The paths of all that the node draws; None where the points of some are the build's."""
        from palladion.core.nodes import Group as CoreGroup
        from palladion.timeline.presence import _subtree

        real = self._real
        if getattr(real, "_local_points", None) is not None:
            return [real]
        paths = {id(m.node): m for m in real.get_family() if m.node is not None and getattr(m, "_local_points", None) is not None}
        drawn = [n for top, alone in vars(real).get("_drawn_now", ((real.node, False),))
                 for n in ((top,) if alone else _subtree(top)) if type(n) is not CoreGroup]
        return [paths[id(n)] for n in drawn] if drawn and all(id(n) in paths for n in drawn) else None

    def _boxes(self, which: str) -> list:
        carriers = self._carriers()
        # Updater traces have their own reached-handle check, even for
        # empty members. Only a direct live view lacks that provenance.
        if not carriers and isinstance(self, _LiveView) and not self._vs.captured and self._real.node is None:
            # Without even one node there is no read for the timeline to
            # bind when a later Transform gives this collection geometry.
            raise NotImplementedError(
                "TRANSFORM_LIVE: an empty collection has no live box to follow. "
                "Start it with a VectorizedPoint, or use get_center() without .live for the origin.")
        return [c._box(which, role=self._real) if lamp_of(c._real) is None else c._lamp_box() for c in carriers
                if "_in_no_box" not in vars(c._real)  # a witness (`ScriptState`)
                and (c._real is self._real or not is_cutter(c._real)) and lamp_of(c._real) is not False and (lamp_of(c._real) or c._real._shaped())]

    def _lamp_box(self) -> tuple[list, list]:
        """A panel of light has no extent that the engine would know: it is where it stands (`handle.lamp_of`)."""
        if self._edits_so_far():
            raise NotImplementedError(f"{_caller_name()} under `.animate` reads where the light {self._real!r} is after it was moved in the same chain: write that as an animation of its own after this one")
        at = [Lin.of(self._real.node.read_world(12 + d, captured=self._vs.captured)) for d in range(3)]
        return at, at

    def _scene_groups(self, anchors: bool) -> list:
        """While `put_start_and_end_on` reads a line's ends (`_captured_ends`): the path's
        own points as they are when the animation starts, constant in its node's
        coordinates under the node's world transform captured there. Every other read of
        the points, and a handle whose geometry is the build's, keeps the refusal
        (`_point_groups`)."""
        local = getattr(self._real, "_local_points", None)
        if local is None or not self._vs.reading_ends:
            if CP.servable(self):  # a live read of constant geometry (`constant_points`)
                return [(CP.mapped_rows(CP.world(self), CP.local(self, anchors)), (None, None, None))] \
                    if self._real.get_num_points() else []
            return self._point_groups(anchors)
        builder = self._vs.builder
        if builder is not None and self._real.node is not None:  # every node whose points the ends read (a tip)
            builder._ends_nodes.append(self._real.node)
        if not self._real.get_num_points():
            return []
        for ov in self._owner_views():
            if ov._ops:
                raise NotImplementedError(f"{_caller_name()} under `.animate` reads the points of {self._real!r} "
                                          f"after its owner {ov._real!r} was moved or sized in the same chain: write "
                                          "the edit that reads them as an animation of its own after this one")
        lie_flat(self._real, False)
        node = self._real.node
        c = self._vs.captured
        W = [[node.read_world(4 * col + row, captured=c) for col in range(4)] for row in range(3)]
        rows = []
        for p in np.asarray(local(anchors), dtype=float):
            x = [add(add(add(W[i][0] * p[0] if p[0] else 0.0, W[i][1] * p[1] if p[1] else 0.0),
                         W[i][2] * p[2] if p[2] else 0.0), W[i][3]) for i in range(3)]
            for op in self._ops:
                if op[0] in _ENDS:
                    raise _after_ends(self)
                x = [add(x[d], op[1][d]) for d in range(3)] if op[0] == "shift" else affine_vector(op[1], x, op[2])
            rows.append(x)
        out = np.empty((len(rows), 3), dtype=object)
        for i, x in enumerate(rows):
            out[i] = x
        return [(out, (None, None, None))]

    # -- a line's ends (V5) -------------------------------------------------------------------
    def put_start_and_end_on(self, start, end):
        """Manim's, under `.animate`: its start and end travel on straight lines from where
        they are when the animation starts (captured) to `start` and `end`, and the family
        follows by the similarity that carries the one pair to the other at each instant
        (`lowering._ends_changes`). Manim's target is the family's image under one planar
        similarity (its `scale`, `rotate` and `shift`), and a chord blend toward such an
        image is itself a planar similarity at each instant, so every point is Manim's: a
        point off the line too (an arced `Line`). That holds where the subject's own
        `scale` is the kernel's plain map (`scales_plainly`); an override (an `Arrow`'s
        keeps its tips' size and resets its stroke width, a subclass's may set its stroke)
        refuses. A line its earlier clips collapsed to a point moves as a point, where Manim
        rebuilds it between the new ends. Written alone in its chain (paint aside): what
        comes before or after it there is an animation of its own."""
        own = _overridden(self, "put_start_and_end_on")
        if own is not None:  # a subclass's own method: run on the view, as any other method
            return own(self, start, end)
        return self._kernel_put_start_and_end_on(start, end)

    def _kernel_put_start_and_end_on(self, start, end):
        """The view's form itself, which `Line`'s and `Placement`'s methods reach on a view
        (a subclass's override delegating to them with `super()`)."""
        a1, b1 = as_point(start, "start"), as_point(end, "end")
        dz = fold(add(b1[2], -a1[2]))
        if is_expr(dz) or dz != 0:
            raise NotImplementedError(f"`.animate.put_start_and_end_on` of {self._real!r} to ends at different "
                                      "depths: the line would turn out of the scene's plane, which Manim "
                                      "interpolates along chords")
        return self._put_ends("put_start_and_end_on", a1, b1, scales=True)

    def _put_ends(self, name: str, a1, b1, *, scales: bool):
        """Records the ends' travel (`put_start_and_end_on`) on every carrier of the family;
        `scales` where Manim's target calls the subject's own `scale`."""
        if self._ops:
            raise NotImplementedError(f"`.animate.{name}` of {self._real!r} after another move, scale or turn in one "
                                      "chain: write that edit as an animation of its own before this one")
        real = self._real
        base = [fold(add(e, -s)) for s, e in zip(real.get_start(), real.get_end(), strict=True)]
        if all(not is_expr(d) and d == 0 for d in base):
            raise NotImplementedError(f"`.animate.{name}` of {real!r}, whose start and end coincide: there is no "
                                      "direction to turn from (Manim rebuilds the line between the new ends, which "
                                      "is a morph, C3 AD8); give it a length before the timeline")
        if is_expr(base[2]) or base[2] != 0:
            raise NotImplementedError(f"`.animate.{name}` of {real!r}, whose ends are not at one depth: its turn "
                                      "would leave the scene's plane, which Manim interpolates along chords")
        if scales and not scales_plainly(real):  # Manim's target calls the subject's own `scale`
            raise NotImplementedError(f"`.animate.{name}` of {real!r}, whose own `scale` "
                                      f"({type(real).__qualname__}.scale) is not the plain map of its points: Manim's "
                                      "target is then not one similarity of the family, which this carries. The form "
                                      "that will carry it is a ReplacementTransform to a copy put on the new ends, "
                                      "which is not available yet (it arrives with the morphs)")
        a0, b0 = self._captured_ends()
        for m in self._carriers():
            m._ops.append(("ends", tuple(a0), tuple(b0), tuple(a1), tuple(b1), next(_SEQ)))
        return self

    def _captured_ends(self) -> tuple:
        """The line's start and end when the animation starts, through the class's own
        `get_start` and `get_end` (an arrow's tip-aware ones), the only reads of the
        points the chain answers."""
        real = self._real
        if any(is_expr(c) for c in getattr(real.node, "points", ())):
            raise NotImplementedError(f"`.animate.{_caller_name()}` of {real!r}, whose own ends are expressions: its "
                                      "shape is drawn from what they read, which the edit cannot take over. Animate "
                                      "what the ends "
                                      "follow (a tracker, or two dots: `P.Line(a.live.get_center(), "
                                      "b.live.get_center())`), or draw the line between fixed ends and give only its "
                                      "place a driver, `P.Line(a, b).shift((x.value, 0, 0))`")
        vs = self._vs
        vs.reading_ends = True
        try:
            return self.get_start(), self.get_end()
        finally:
            vs.reading_ends = False

    def set_angle(self, angle, about_point=None):
        """`Line.set_angle` under `.animate`: Manim turns the line about `about_point` (its
        start) by the angle it lacks, read when the animation starts, and interpolates
        the points along chords; here the ends travel those chords and the family follows
        by the similarity they carry (`put_start_and_end_on`), Manim's point for every
        point of the family, an arrow's tips included (its `rotate` is the plain map)."""
        if not callable(getattr(type(self._real), "set_angle", None)):
            raise AttributeError(f"{type(self._real).__name__!r} object has no attribute 'set_angle'")
        own = _overridden(self, "set_angle")
        if own is not None:  # a subclass's own method: run on the view, as any other method
            return own(self, angle, about_point) if about_point is not None else own(self, angle)
        return self._kernel_set_angle(angle, about_point)

    def _kernel_set_angle(self, angle, about_point=None):
        """The view's form itself, which `Line.set_angle` reaches on a view."""
        start, end = self._captured_ends()
        about = as_point(start if about_point is None else about_point, "about_point")
        v = [add(e, -s) for s, e in zip(start, end, strict=True)]
        turn = add(angle, -X.arctan2(v[1], v[0]))
        cs, sn = X.cos(turn), X.sin(turn)

        def turned(q):
            dx, dy = add(q[0], -about[0]), add(q[1], -about[1])
            return point([add(about[0], add(cs * dx, -(sn * dy))), add(about[1], add(sn * dx, cs * dy)), q[2]])

        # Manim's `set_angle` turns the family (`rotate`, the plain map for every subject):
        # one similarity, which the ends carry; each end keeps its depth
        return self._put_ends("set_angle", turned(start), turned(end), scales=False)

    def get_critical_point(self, direction):
        from .placement import _direction

        direction = _direction(direction)
        boxes = self._boxes("anchor" if self._BOUNDARY_ANCHORS else "points")
        if not boxes:
            return np.zeros(3)
        return point([_extremum(boxes, d, direction[d]).value() for d in range(3)])

    def get_extremum_along_dim(self, points=None, dim: int = 0, key: float = 0):
        if points is not None:
            return super().get_extremum_along_dim(points, dim, key)
        return _extremum(self._boxes("anchor" if self._BOUNDARY_ANCHORS else "points"), dim, key).value()

    def _reduce_across_dimension(self, take_min: bool, dim: int, skip: frozenset = frozenset()):
        values = [(lo if take_min else hi)[dim] for lo, hi in self._boxes("points")]
        # Manim's reduce_across_dimension: a member with no points contributes 0
        values += [Lin(0.0) for m in self._real._geometry_family()
                   if not m._carries() and not m._geometry_children()]
        return lin_reduce(values, take_min) if values else Lin(0.0)

    # -- what edits do -----------------------------------------------------------------------
    def _shift_in(self, v):
        """A move is recorded in the scene's coordinates: what reads of the chain's box add,
        and what the lowering takes into a part's own coordinates against its owners as
        they stand at the move's start (`lowering._item_move`)."""
        return v

    def _affine_in(self, func, L, about, *, local_pivot=False):
        """An edit about a point stays in the scene's coordinates, as a move does: the
        chain's box reads are the scene's, and the lowering takes the composed map into a
        member's own frame as it stands at the start (`lowering._member_changes`)."""
        if not local_pivot:
            self._fixed_pivot = True
        return func, L, about

    def _shift_own(self, v) -> None:
        if any(op[0] in _ENDS for op in self._ops):
            raise _after_ends(self)
        self._ops.append(("shift", as_point(v, "shift"), next(_SEQ)))
        _check_edit(self)  # refused at the author's line if it cannot follow its owners' edits before it

    def _affine_own(self, func, L, about) -> None:
        if any(op[0] in _ENDS for op in self._ops):
            raise _after_ends(self)
        if L is None:
            raise NotImplementedError(f"{_caller_name()} under `.animate` maps the points of {self._real!r} by a "
                                      "function that is not linear: that is a map of the points, not a change of a "
                                      "node's transform: write it as ApplyPointwiseFunction(f, mob, run_time=1)")
        turn = self._vs.turning[-1] if self._vs.turning else None
        L = np.asarray(L)
        if L.dtype != object:
            L = L.astype(float)
            if turn is None and np.any(np.abs(L - np.diag(np.diag(L))) > _TOL):
                self._turned = True  # its box is that of its mapped points
                plane = in_plane(L) if getattr(self._vs.builder, "WHOLE", False) else None
                if plane is not None and plane[2] is None:
                    turn = plane[0]
        self._ops.append(("affine", L, about, turn, next(_SEQ)))
        if turn is not None:
            self._turned = True
        _check_edit(self)  # refused at the author's line if it cannot follow its owners' edits before it
        self._check_size_followed()

    def _check_size_followed(self) -> None:
        """Refuses a second stretch in the chain of what takes its size from another part: how much of the two goes along with
        that part is not what the two make together."""
        def uneven(op) -> bool:
            along = along_axes(op[1]) if op[0] == "affine" and op[3] is None else (1.0, 1.0)
            return along is None or not _alike(along[0], along[1])

        node = self._real.node
        if node is None or sum(map(uneven, self._ops)) < 2:
            return
        from palladion.timeline.presence import _read_targets

        moved = {id(w._real.node) for w in self._vs.views.values() if w is not self and w._ops}
        if any(id(r.node) in moved for r in _read_targets([v for v in self._goes_by(node, "scale") if is_expr(v)])):
            raise NotImplementedError(
                f"{_caller_name()} under `.animate` stretches {self._real!r} a second time in one chain, and its size follows "
                "another part of what the chain moves: write each stretch as a play of its own")

    def _frame_edit(self, L, about, v) -> None:
        if v is not None:
            self._shift_own(v)
        else:
            self._affine_own(None, L, about)

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None):
        from .placement import _direction, _linear_number

        a, axis_ = _linear_number(angle, "rotate"), _direction(axis)
        if abs(axis_[0]) > _TOL or abs(axis_[1]) > _TOL:  # in space: rigid, where Manim's points take their chords
            from .spin import Turn

            u = np.asarray(axis_, dtype=float)
            self._vs.turning.append(Turn(tuple(float(c) for c in u / np.linalg.norm(u)), a))
        else:
            self._vs.turning.append(a if axis_[2] > 0 else -a)
        try:
            return super().rotate(angle, axis, about_point=about_point, about_edge=about_edge)
        finally:
            self._vs.turning.pop()

    def turn_to(self, turn, *, about_point=None, about_edge=None):
        turn_to.record(self, turn, about_point, about_edge)
        return self

    @property
    def become(self):
        """Of an updater, which moves and paints one shape: another shape is not its to give."""
        idioms.raise_idiom(idioms.row("Mobject", "become")._replace(
            form="An updater's function moves, sizes, turns and paints the shape it is given. A shape whose points change is made "
            "once, from values: `P.Line(a, b.live.get_center())`, `P.Circle(radius=r.value)`, a text of a number "
            "`P.DecimalNumber(v.value)`. One shape into another is an animation, `scene.play(mob.animate.become(other))`"),
            idioms.IdiomError)

    def scale(self, scale_factor, scale_stroke: bool = False, *, about_point=None, about_edge=None):
        from .vector import VectorFamily

        if scale_stroke and not isinstance(self._real, VectorFamily):
            raise TypeError(f"scale() got an unexpected keyword argument 'scale_stroke': {type(self._real).__name__} "
                            "is not a vector handle")
        k = fold(scale_factor)
        if not is_expr(k):
            if scale_stroke:  # a vector handle's option (Manim's VMobject.scale): the stroke widths too
                return super().scale(k, True, about_point=about_point, about_edge=about_edge)
            return super().scale(k, about_point=about_point, about_edge=about_edge)
        if scale_stroke:
            self.set_stroke(width=abs(k) * self.get_stroke_width())
        return self._sized(np.diag(np.array([k, k, k], dtype=object)), about_point, about_edge)

    def stretch(self, factor, dim: int, *, about_point=None, about_edge=None):
        f = fold(factor)
        if not is_expr(f):
            return super().stretch(f, dim, about_point=about_point, about_edge=about_edge)
        L = np.identity(3).astype(object)
        L[dim, dim] = f
        return self._sized(L, about_point, about_edge)

    def _sized(self, L, about_point, about_edge):
        """A scale or stretch by a factor read from the state at the start (`scale_to_fit_width`,
        `match_height`, ...): an expression of the captured box, along the axes."""
        local_pivot = about_point is None
        if local_pivot:
            about_point = self.get_critical_point(C.ORIGIN if about_edge is None else about_edge)
        about = as_point(about_point, "about_point")
        for m in self._carriers():
            m._affine_own(*m._affine_in(lambda points: points, L, about, local_pivot=local_pivot))
        return self

    @property
    def placement(self):
        from .pose import taken

        return taken(self)

    @placement.setter
    def placement(self, placement) -> None:
        from .pose import record

        record(self, placement)

    def place_in(self, area, align=C.UL, *, breaks=None):
        """What `area.place(mob, align)` does at rest, in motion (`layout.moving_in`)."""
        if self._takes_room is not None:
            return self._takes_room(area)
        from palladion.layout.moving_in import record

        record(self, area, align, breaks)
        return self

    def flip(self, axis=C.UP, *, about_point=None, about_edge=None):
        """Manim's flip under `.animate` interpolates the points along chords: a flip about an
        axis in the plane along x or y is a stretch by -1 across both other axes (z too, which
        moves only what lies off the pivot's plane), and that motion. What is 3D is turned over."""
        from .placement import _direction
        from .spin import solid

        if any(solid(m._real.node) for m in self._carriers() if m._real.node is not None):
            return self.rotate(C.PI, axis, about_point=about_point, about_edge=about_edge)

        a = _direction(axis)
        if abs(a[2]) < _TOL and (abs(a[0]) < _TOL) != (abs(a[1]) < _TOL):
            L = -np.identity(3)
            L[0 if abs(a[1]) < _TOL else 1] *= -1

            def func(points):
                return points @ L.T

            return self.apply_points_function_about_point(func, about_point, about_edge, linear=L)
        return super().flip(axis, about_point=about_point, about_edge=about_edge)

    def _set_members(self, members) -> None:
        raise _membership(self._real, _caller_name())

    def add_background_rectangle(self, *args, **kwargs):
        """Adds a member (the rectangle): refused on either kind of view before anything
        is read (a typeset's would centre its real node on its ink)."""
        raise _membership(self._real, "add_background_rectangle", ".animate" if self._vs.builder is not None
                          else ".live")

    def _fills(self) -> bool:
        """Whether it has a fill where the chain stands: as the chain last said, else as the lines
        before it leave it."""
        if "_unfilled" not in self.__dict__:
            self.__dict__["_unfilled"] = not self._vs.fills(self._real)
        self.__dict__["_as_filled"] = _style._SHOWING  # it is given an opacity by what has a fill
        return not self.__dict__["_unfilled"]

    def _say_fill(self, filled: bool) -> None:
        filled = filled or not self._stroked()  # hidden, not left to its stroke (`StyleMixin._made_filled`)
        self.__dict__.update(_unfilled=not filled, _as_filled=_style._SHOWING)
        self._vs.says_fill(self._real, filled, shown=_style._SHOWING)

    def _stroked(self) -> bool:
        return not _is_zero(self._paint["stroke_width"]) if "stroke_width" in self._paint else self._real._stroked()

    # A paint of the handle alone (`family=False`) on one whose members are declared on
    # demand: Manim's has no points of its own, so the paint stays its own, drawn by none
    # of its members. An undeclared typeset keeps it in its own record (`_own_alone`) and
    # declares nothing, as the direct call does; any other declares first.
    def set_fill(self, *args, **kwargs):
        if self.__dict__["_on_demand"] and not kwargs.get("family", args[2] if len(args) > 2 else True) \
                and not self._own_alone():
            self._resolve_for_view()
        return super().set_fill(*args, **kwargs)

    def set_stroke(self, *args, **kwargs):
        family = kwargs.get("family", args[4] if len(args) > 4 else True)
        if self.__dict__["_on_demand"] and not family and not self._own_alone():
            self._resolve_for_view()
        out = super().set_stroke(*args, **kwargs)
        if not family and kwargs.get("background", args[3] if len(args) > 3 else False) and self._own_alone():
            # its background stroke is the handle's record, not `_set_paint`'s: the real one takes it as the
            # direct call does (the view's copy is what the chain reads)
            from .handle import settling

            real = self._real
            with settling():
                type(real).set_stroke(real, *args, **kwargs)
        return out

    def _own_alone(self) -> bool:
        """Whether a paint now is of the handle alone and the real one keeps it in its own
        record, drawn by nothing (V6's `_own_paint`): a typeset whose glyphs are not
        declared, painted under no paint of its whole (the outermost call decides,
        `GlyphTypeset._painting`)."""
        return _keeps_own_paint(self._real) and self.__dict__.get("_paint_scope", "own") == "own"

    def _lower_to_node(self) -> None:
        self._view()

    def _get_paint(self, name: str):
        name = self._real._said_of(name) or name
        own = self.__dict__.get("_own_paint")
        if own and name in own and self._vs.builder is not None:  # `.live`, `at_start`: the engine's state
            # A typeset's own paint (`_set_paint`): this chain's, or its record's as it stood when the chain
            # was written, which a paint of its whole before the chain makes stale (`_own_paint_read_before`).
            if name not in self.__dict__["_own_written"]:
                self.__dict__["_own_read"].add(name)
            return own[name]
        if name in self._paint:
            v = self._paint[name]
            return v * (1 / STROKE_WIDTH_UNIT) if name == "stroke_width" else v  # recorded in engine units
        real = self._real
        cleared = self._vs.builder is not None and name in real.__dict__.get("_own_cleared", ())
        if self._vs.builder is not None and _keeps_own_paint(real):
            if self.__dict__.get("_paint_scope") == "own":
                # Read for a paint of it alone, which its record keeps as a number: the base its
                # glyphs start from, as the direct call reads it (`_own_paint_read_before`).
                if cleared:
                    raise NotImplementedError(
                        f"`.animate` reads the {name} of {real!r} alone (`family=False`), which a chain of its whole "
                        "written before this one replaced: its own paint is kept as a number, and the value it has "
                        f"when this chain starts is a value of the engine's state. {_own_remedy(_read_alone(name))}")
                from .style import StyleMixin

                v = StyleMixin._get_paint(real, name)
                if not _constant(v):
                    raise NotImplementedError(
                        f"`.animate` reads the {name} of {real!r} alone (`family=False`), which varies (an "
                        f"expression, {v!r}): its own paint, which none of its glyphs draws, is kept as a number. "
                        f"{_own_remedy(_read_alone(name))}")
                self.__dict__["_own_read"].add(name)
                return v
        if cleared:  # declared since or not: what draws its glyphs is read only after that chain
            self.__dict__["_own_after_whole"].add(name)
        kept = self._kept_in()  # a surface's fill is its material's, a line's stroke its own
        if not self._paints() and name not in kept:
            return self._style[name]
        if name.endswith("color"):
            raise NotImplementedError(f"{_caller_name()} under `.animate` reads the colour {self._real!r} has when "
                                      "the animation starts, which a colour of the SDK cannot hold: set the colour "
                                      "outright")
        v = self._real.node.read(kept.get(name, name), 0, captured=self._vs.captured)
        return v * (1 / STROKE_WIDTH_UNIT) if name == "stroke_width" else v

    def _set_background(self, key, value):
        super()._set_background(key, value)
        self.__dict__.setdefault("_undrawn_paint", set()).add("background_stroke_" + key)

    def fade(self, darkness=.5, family=True):
        # The background stroke and a collection's own style have no clips.
        # Read their starting record unless already written in this chain.
        if self._vs.builder is not None and (family or not self._own_alone()):
            props = ["background_stroke_opacity"]
            if not self._paints() and not self._kept_in():
                props.extend(("fill_opacity", "stroke_opacity"))
            for name in props:
                if name not in self.__dict__.get("_undrawn_paint", ()):
                    record, key = undrawn_field(self, name)
                    record[key] = X.read(_StyleRead(self._real, name))
        return super().fade(darkness, family)

    def fade_to(self, color, alpha, family: bool = True):
        """Manim's `fade_to`: fill and stroke both become the blend, `alpha` of the way to
        `color`, of the one colour Manim's `get_color` reads: the fill's, or the stroke's
        when the fill is fully transparent. Each is the chain's own edit or the value the
        animation starts with (read there, as an expression, and chosen there). A handle
        whose members are declared on demand declares them first: each blends from its own."""
        if self.__dict__["_on_demand"]:
            self._resolve_for_view()
        if self._has_own_points() and self._paints():
            target = [float(c) for c in _color(color)]
            node = self._real.node
            if any(_gradients.paint_of(node, part) is not None for part in _gradients.PARTS):
                raise NotImplementedError(f"`.animate.fade_to` on {self._real!r}, which is painted with a gradient or a picture: say "
                                          "what it becomes, `.animate.set_fill(P.LinearGradient(...))` or a colour")

            def now(name, i):
                if name in self._paint:
                    return self._paint[name][i] if name.endswith("color") else self._paint[name]
                return node.read(name, i, captured=self._vs.captured)

            clear = fold(now("fill_opacity", 0))
            clear = clear == 0 if not is_expr(clear) else X.eq(clear, 0.0)
            cur = [(now("stroke_color", i) if clear else now("fill_color", i)) if isinstance(clear, bool) else
                   X.where(clear, now("stroke_color", i), now("fill_color", i)) for i in range(3)]
            blend = tuple(add(c, alpha * add(t, -c)) for c, t in zip(cur, target, strict=True))
            self._paint["fill_color"] = self._paint["stroke_color"] = blend
        elif self._has_own_points() and self._is_line():
            now = self._paint.get("stroke_color") or [self._real.node.read("stroke_color", i, captured=self._vs.captured) for i in range(3)]
            self._set_paint("stroke_color", _computed([add(c, alpha * add(float(t), mul(-1.0, c))) for c, t in zip(now, _color(color), strict=True)]))
        elif self._has_own_points() and self._material():  # a surface: the blend of its material's colour
            # as `get_color`: the stroke's colour where the fill is clear, by the chain's fill opacity, else the
            # handle's base one (its value at the chain's start), which must be a number to choose by
            opacity = fold(self._paint["fill_opacity"] if "fill_opacity" in self._paint
                           else self._real.node.base(SURFACE_PAINT["fill_opacity"]))
            if is_expr(opacity) or not isinstance(opacity, (int, float)):
                raise NotImplementedError(f"`.animate.fade_to` on {self._real!r} chooses its fill's colour or its "
                                          "stroke's by whether the fill is clear, and its fill opacity is not a "
                                          "number (it varies with an expression): set the fill's opacity outright in "
                                          "the chain first")
            clear = opacity == 0
            cur = self._style.get("stroke_color", self._paint.get("stroke_color")) if clear else self._paint.get(
                "fill_color")  # a surface's stroke (width 0) is kept in the style
            if cur is None:
                raise NotImplementedError(f"`.animate.fade_to` reads the colour {self._real!r} has when the animation "
                                          "starts, which a surface's material holds linear and a colour of the SDK "
                                          "cannot hold as it varies: set the colour outright")
            self._set_paint("fill_color", _computed(mm.interpolate_color(cur, _color(color), alpha)))
        if family:
            for m in self.submobjects:
                m.fade_to(color, alpha)
        return self

    def _set_paint(self, name: str, value) -> None:
        """A paint target, as the handle's own setter (`StyleMixin._set_paint`) would
        write it: on the node's paint, or a surface's fill on its material
        (`SURFACE_PAINT`), a line's stroke on its node (`LINE_PAINT`); what the handle's setter refuses is refused here too."""
        real = self._real
        if (name := real._said_of(name)) is None:
            return
        own = self.__dict__.get("_own_paint")
        if self._own_alone():
            # A typeset's own paint while its glyphs are undeclared: its own record, the real
            # one's as the direct call writes it (V6's seam), declaring nothing and drawing
            # nothing (Manim's parent has no points); the view's copy is what the chain reads.
            # The record is a base once the glyphs are declared (`_settle_own_paint`), kept as plain
            # numbers: a value that varies (a read, a parameter, time) is refused, as the value it would store.
            from .handle import settling

            value = _paint_color(value, real) if name.endswith("color") else _one_value(value, name)
            if not _constant(value):
                raise NotImplementedError(
                    f"`.animate` sets the {name} of {real!r} alone (`family=False`) to a value that is not "
                    f"{'a constant colour' if name.endswith('color') else 'a number'} ({value!r}): while its glyphs "
                    "are not declared its own paint, which none of them draws, is kept as plain numbers. Set it as "
                    f"{_own_setter([name])} instead")
            with settling(), real._painting(False):  # the timeline's edit, never the author's base edit
                real._set_paint(name, value)
            self.__dict__["_own_paint"] = {**(own or {}), name: real.__dict__["_own_paint"][name]}
            self.__dict__["_own_written"].add(name)
            return
        if own and name in own:  # a paint drawn is the typeset's own too, as Manim's is
            self.__dict__["_own_paint"] = {k: v for k, v in own.items() if k != name}
        if _keeps_own_paint(real) and _drop_own(real, name):  # and the real one's: a later chain reads what
            # this one draws, if the timeline plays this one first (`_own_paint_read_before`)
            real.__dict__["_own_cleared"] = frozenset((*real.__dict__.get("_own_cleared", ()), name))
        value = _paint_color(value, real, self.sheen_direction) if name.endswith("color") else _one_value(value, name)
        if name == "fill_color" and self._material() and real.node.clear is not None:
            from palladion.three_d.clear import refuse_beside

            refuse_beside(type(real).__name__, "color", real.node._clear_said)
        if self._material() and isinstance(value, Paint):
            raise NotImplementedError(f"{real!r}.animate: the colour of a surface does not change into an image yet. Give it the image "
                                      "before the scene plays, or show another surface in its place: `P.FadeTransform(it, other)`")
        pictured = name.endswith("color") and self._paints() and _gradients.fixed(
            _gradients.given(real.node, _gradients.part_of(name)))
        if pictured and getattr(self._vs.builder, "_keeps_pictures", False):
            return
        if name.endswith("color") and self._paints() and (isinstance(value, Paint) or pictured):
            _gradients.expect(real.node, _gradients.part_of(name), value, self._vs.builder._made_seq)
        if self._is_line():
            self._refuse_of_a_line(name, value)
        if self._paints() or name in self._kept_in():
            self._paint[name] = value * STROKE_WIDTH_UNIT if name == "stroke_width" else value
            own = real.node
            if all(n is own for n in real._paint_nodes()):  # it draws itself: the nodes that
                self._drawn_whole.add(name)  # draw it at the hand-over start from this
            else:
                self._drawn_whole.discard(name)
        elif self._material():
            v = fold(value)
            if name == "stroke_width" and (is_expr(v) or v != 0):
                raise NotImplementedError(f"`.animate` strokes {real!r}: a surface's mesh lines (a stroke of width "
                                          f"{value!r}) are not drawn by the package: draw lines over it, or leave the "
                                          "width 0")
            self._style[name] = value  # a stroke of width 0: its colour and opacity draw nothing
        elif self._is_line():
            self._style[name] = value  # a fill of none: its colour draws nothing
        elif isinstance(self.node, CutterPlace):  # it is not drawn, whatever its colours
            self._style[name] = value
        elif self.node is not None and not real._owns_members() and not real._PAINTED_ELSEWHERE:
            raise NotImplementedError(f"`.animate` paints {real!r}: a {self.node.type_name} node has no {name} the "
                                      "package draws: paint the shapes it holds instead")
        else:
            self._style[name] = value
            # A collection has no clip of its own, but a script can read
            # its paint record. Record actual writes, including resets.
            self.__dict__.setdefault("_undrawn_paint", set()).add(name)

    def _set_stroke_form(self, name: str, value, family: bool = True, member: bool = False):
        raise NotImplementedError(f"`.animate.set_{name}(...)`: how a stroke is drawn at its ends and corners holds for "
                                  f"the whole film. Give {name}= where the object is made, or morph it into one drawn "
                                  "the other way")

    # What is no value of progress: it holds from the frame the chain starts in (`AnimationBuilder._said`).
    def _say(self, what: str, value) -> None:
        self.__dict__.setdefault("_says", {})[what] = value

    @property
    def z_index(self):
        return self.__dict__.get("_says", {}).get("z_index", self._real.z_index)

    @z_index.setter
    def z_index(self, value) -> None:
        self.set_z_index(value)

    @property
    def visible(self):
        return self.__dict__.get("_says", {}).get("visible", self._real.visible)

    @visible.setter
    def visible(self, value) -> None:
        Mobject.visible.fset(self, value)

    def _put_z_index(self, value) -> None:
        self._say("z_index", value)

    def _put_visible(self, value) -> None:
        self._say("visible", value)

    def _put_order(self, order: str) -> None:
        self._say("order", order)

    def _put_beside(self, named) -> None:
        self._say("beside", named)

    # A tracker's value (tracker.py): read when the animation starts, a target recorded.
    def _get_tracked(self) -> tuple:
        if "value" in self._values:
            return self._values["value"]
        node = self._real.node
        return tuple(node.read("value", i, captured=self._vs.captured) for i in range(type(node).value.components))

    def _set_tracked(self, components: tuple) -> None:
        self._values["value"] = tuple(fold(c) for c in components)

    def _get_number(self, name: str):
        if name in self._values:
            return self._values[name][0]
        return self._real.node.read(name, 0, captured=self._vs.captured)

    def _set_number(self, name: str, value) -> None:
        self._values[name] = (fold(_one_value(value, name)),)

    def _cast_ends_at(self, ends: list, said: tuple) -> None:
        """What the nodes of the object's shadow, glow or blur end at, and what the author said that is so."""
        to = self.__dict__.setdefault("_cast_ends", {})
        for node, prop, value in ends:
            to[id(node), prop] = node, prop, tuple(map(fold, value))
        self.__dict__.setdefault("_casts_become", []).append(said)

    # How much of a curve in space there is (three_d/lines.py).
    def _say_part(self, other, a, b) -> None:
        from palladion.three_d import lines

        lines.record_part(self, other, a, b)

    # The light of a surface (three_d/emission.py): the values it is made of, as what an object casts.
    def _shines(self, **said) -> None:
        from palladion.three_d import emission

        emission.record(self, said)

    def _get_light(self) -> tuple:
        from palladion.three_d import emission

        return emission.recorded(self)

    # A surface's roughness, metalness and translucency (three_d/coloring.py), the same way.
    def _shine(self, name: str):
        return self._get_number(name)

    def _set_shine(self, name: str, value) -> None:
        from palladion.three_d.images import SAID, ImagePaint, sheen_of, shone

        if name == "sheen" and not isinstance(value, ImagePaint) and shone(self._real.node, name) is None:
            self._values[name] = tuple(map(fold, sheen_of(value)))
            return
        if self._real.node.clear is not None:
            from palladion.three_d.clear import refuse_beside

            refuse_beside(type(self._real).__name__, name, self._real.node._clear_said)
        said = SAID.get(name, name)
        if self._real._shine(name) is None or shone(self._real.node, name) is not None or not (isinstance(fold(value), (int, float)) or is_expr(fold(value))):
            raise NotImplementedError(f"`.animate` sets the {said} of {self._real!r}: from a number to a number, not from or "
                                      f"to an image yet. Give it the image before the timeline, `it.set({said}=...)`")
        self._values[name] = (fold(value),)

    # And the colour of the light that goes through a thin one.
    def _through_color(self):
        from palladion.theme.colors import linear_to_srgb

        node, said = self._real.node, self._values.get("translucent_color")
        return self._real._through_color() if said is None or node.own_through else linear_to_srgb(said)

    def _set_through_color(self, value) -> None:
        from palladion.theme.colors import color, srgb_to_linear
        from palladion.three_d.images import ImagePaint

        if self._real.node.own_through or isinstance(self._real._through_color(), ImagePaint) or value is None or isinstance(value, ImagePaint):
            raise NotImplementedError(f"`.animate` sets the translucent_color of {self._real!r}: from a colour to a colour, not from or to an image "
                                      "or the surface's own colour yet. Give it a colour before the timeline, `it.set(translucent_color=...)`")
        self._values["translucent_color"] = tuple(map(fold, srgb_to_linear(color(value))))

    # And how widely it scatters that light: two numbers of the node's, from any to any.
    def _through_spread(self):
        return self.__dict__.get("_spread_to", self._real._through_spread())

    def _set_through_spread(self, value) -> None:
        from palladion.three_d.images import spread_of

        straight, wide = (0.0, 0.0) if value is None else spread_of(type(self._real).__name__, fold(value))
        self._values["translucent_straight"], self._values["translucent_roughness"] = (fold(straight),), (fold(wide),)
        self.__dict__["_spread_to"] = value

    def _put_cut_color(self, color) -> None:
        """The colour of its cut faces (`mobject/cuts.py`)."""
        from .cuts import from_own

        from_own(self._real)
        self._values["cut_color"] = tuple(srgb_to_linear(color))

    # And the tint and the roughness of a clear one.
    def _said_clear(self):
        return self._real._said_clear()

    def _set_clear(self, value) -> None:
        from palladion.three_d.clear import toward

        self._values.update(toward(self._real, value))

    # -- the clips ----------------------------------------------------------------------------
    def _changes(self, builder: AnimationBuilder, index: int, count: int) -> list[Change]:
        out = []
        node = self._real.node

        def r_of(p):
            return builder.alpha(p, index, count)

        if self._ops:
            out.extend(_placement_changes(self, node, r_of))
        ways = self.__dict__.get("_way_there", {})  # of a value that goes another way than straight: its components at a share of it
        out += _toward_changes(builder, index, count, node, [*self._paint_targets(), *(v for v in self._values.items() if v[0] not in ways)],
                               points=("value",))
        out += [Change(node, prop, lambda p, cur, way=way: way(r_of(p)), destination=self._values[prop]) for prop, way in ways.items()]
        for cast, prop, target in self.__dict__.get("_cast_ends", {}).values():
            out += _toward_changes(builder, index, count, cast, [(prop, target)])
        for name, paint in self._paint.items():  # and the colours of its gradient, where it has one
            if name.endswith("color") and self._paints():
                part = _gradients.part_of(name)
                turning = _gradients.turning(node, part, paint, r_of)
                for stop, prop, target in _gradients.targets(node, part, paint):
                    if prop == "translation" and turning is not None:
                        out.append(Change(stop, prop, turning, destination=target))
                        continue
                    out += _toward_changes(builder, index, count, stop, [(prop, tuple(map(fold, target)))])
        return out

    def _paint_targets(self) -> list[tuple]:
        """Each recorded paint as `(node property, target components)`: a surface's fill
        on its material (its colour linear, as `StyleMixin._set_material` writes it)."""
        kept = self._kept_in()
        out = []
        for name, v in self._paint.items():
            if isinstance(v, Paint):
                v = _gradients.middle(v)
            target = tuple(fold(c) for c in v) if name.endswith("color") else (fold(v),)
            if kept:
                name = kept[name]
                if name == "base_color":
                    if self.node.shader is not None:
                        from palladion.three_d.materials import refuse_color

                        refuse_color(type(self).__name__, self.node)
                    if any(m.kind == "color" for m in self.node.maps):
                        raise NotImplementedError("a surface's colour is an image, which does not change into one colour yet: "
                                                  "show another surface in its place (`P.FadeTransform`), or `.set_color(...)` at once")
                    if self.node.color_by is not None:  # its colours give way to the one
                        out.append(("color_by_share", (0.0,)))
                    target = tuple(srgb_to_linear(target))
            out.append((name, target))
        return out

    def _paint_changes(self, builder: AnimationBuilder, index: int, count: int, node) -> list[Change]:
        """The paint this view recorded, written on `node` (one that draws the handle's
        paint, `Mobject._paint_nodes`), each from that node's own value at the start. Of a text whose glyphs took other
        shapes, an opacity goes to the fills of those that have one."""
        paints = self._paint_targets()
        if self.__dict__.get("_as_filled") and (glyph := _glyph(self._real, node)) is not None \
                and glyph.__dict__.get("_fill_said"):
            said = dict(paints)
            if not fills(glyph, getattr(builder, "_made_seq", None)):
                paints = [p for p in paints if p[0] != "fill_opacity"]
            elif "fill_opacity" not in said and "stroke_opacity" in said:
                paints = [*paints, ("fill_opacity", said["stroke_opacity"])]
        return _toward_changes(builder, index, count, node, paints)


def fills(real, line: int | None = None) -> bool:
    """Whether `real` has a fill for the item made at `line` (its `_made_seq`; None: as the script
    stands): as the last item made before it says (`_View._say_fill`, a `Transform`'s target), else as it
    was made. Asked again at the build it answers the same, whatever the script says later."""
    said = real.__dict__.get("_fill_said", {})
    before = [at for at in said if line is None or at < line]
    return said[max(before)] if before else real._made_filled()


def _glyph(real, node):
    """The glyph of the text `real` that `node` draws; None where that is `real` itself."""
    return next((g for g in vars(real).get("_glyphs") or () if g.node is node), None)


def say_fill(real, line: int, filled: bool) -> None:
    """The item made at `line` gives `real` a fill, or takes it."""
    real.__dict__["_fill_said"] = {**real.__dict__.get("_fill_said", {}), line: filled}


def _line_of(site) -> str:
    return f"{site[0].rsplit('/', 1)[-1]}:{site[1]}" if site and site[1] else "its line"


def refuse_filled_since(compiler, item, handles, what: str, *, chain: bool = False) -> None:
    """Refuses `item`, which gives `handles` an opacity and was written while they had no fill, where one of
    them has a fill when it plays: that fill would keep the opacity it has."""
    both = "`.animate.set_stroke(opacity=...).set_fill(opacity=...)`"
    for h, node in ((h, n) for h in handles if h._paints() for n in h._paint_nodes()):
        if (steps := compiler.steps_about(node, "fill_opacity", item)) is None:
            continue  # an updater writes its fill all through the item, whatever the item says of it
        if (glyph := _glyph(h, node)) is not None and fills(glyph, getattr(item, "_made_seq", None)):
            continue  # `_View._paint_changes`
        met, after = steps
        if met:
            held = compiler.held_since(node, "fill_opacity", met, at=item)
        else:
            held = compiler.held(node, "fill_opacity", at=item, beyond=len(after))
        if met and held is None:
            of = "that shape" if chain and h is not item.mobjects[0] else "it"
            raise NotImplementedError(
                f"{what} of {h!r}, which was made without a fill, would leave the one that the updater at "
                f"{_line_of(met[-1][-1])} has given it as it is. " + (
                    f"To change that fill too, say both, in a chain of {of} alone: {both}; to leave it, "
                    "`.animate.set_stroke(opacity=...)`" if chain else
                    "Say first what its fill is, on a line before this play: `shape.set_fill(opacity=...)`"))
        if held is not None and held[0] > 0:
            raise NotImplementedError(
                f"{what} of {h!r} was written while it had no fill, and it has one, of opacity {held[0]:g}, when this "
                f"plays. Write the line after the one that fills it{f', or say both here: {both}' if chain else ''}")


def _keeps_own_paint(real) -> bool:
    """Whether `real` is a typeset whose glyphs are not declared, which keeps its own paint
    (`family=False`) in a record (V6's `_own_paint`) while its node draws its glyphs."""
    return getattr(type(real), "_own_only", None) is not None and real._glyphs is None


_OWN_SETTERS = {"fill_color": "set_fill(color=", "fill_opacity": "set_fill(opacity=",
                "stroke_color": "set_stroke(color=", "stroke_width": "set_stroke(width=",
                "stroke_opacity": "set_stroke(opacity="}


_PAINT_ORDER = ("fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")


def _and(names) -> str:
    names = list(names)
    return names[0] if len(names) == 1 else ", ".join(names[:-1]) + " and " + names[-1]


def _own_setter(names) -> str:
    """The calls that set a typeset's own `names` to constants: both opacities by one
    `.set_opacity(<a number>, family=False)`, each other by its setter."""
    names = set(names)
    calls = []
    if {"fill_opacity", "stroke_opacity"} <= names:
        calls.append("set_opacity(<a number>, family=False)")
        names -= {"fill_opacity", "stroke_opacity"}
    for n in sorted(names, key=_PAINT_ORDER.index):
        calls.append(f"{_OWN_SETTERS[n]}{'<a colour>' if n.endswith('color') else '<a number>'}, family=False)")
    return "`." + ".".join(calls) + "`"


def _own_remedy(names, lead: str = "Set") -> str:
    """The remedy for a read of a typeset's own paint: set it in the chain as constants."""
    names = sorted(names, key=_PAINT_ORDER.index)
    return (f"{lead} its {_and(names)} in this chain first, as {_own_setter(names)} before the call that reads "
            + ("it" if len(names) == 1 else "them"))


def _read_alone(name: str) -> list:
    """What a paint of a typeset alone reads with `name`: Manim's `fade` reads both opacities."""
    return ["fill_opacity", "stroke_opacity"] if name.endswith("opacity") else [name]


def _constant(value) -> bool:
    """Whether a paint value (normalised: a colour, or one value) is what a node's base holds
    as a typeset's own paint: real numbers once folded, nothing else (no read, captured or
    live, no parameter, no time, no sentinel such as `FROM_CURRENT`)."""
    return all(isinstance(c, numbers.Real) and not isinstance(c, (bool, np.bool_))
               for c in (fold(x) for x in (tuple(value) if isinstance(value, (tuple, list, np.ndarray))
                                           else (value,))))


def _drop_own(real, name: str) -> bool:
    """Drops `name` from a typeset's own record (replaced, not changed: a view shares it);
    whether it held one."""
    own = real.__dict__.get("_own_paint")
    if own and name in own:
        real.__dict__["_own_paint"] = {k: v for k, v in own.items() if k != name}
        return True
    return False


def _toward_changes(builder: AnimationBuilder, index: int, count: int, node, targets,
                    points: tuple = ()) -> list[Change]:
    """A change of `node` toward each `(prop, target)`: a tween from the current value
    where the target is numbers and nothing staggers, else a clip of progress. A prop in
    `points` is Manim's points (a tracker's value), which an arc (`.animate(path_arc=...)`)
    carries along it, as the Transform's path does; colours and widths go straight."""
    def r_of(p):
        return builder.alpha(p, index, count)

    arc = getattr(builder, "_path_arc", None)  # an updater's chain has none: straight
    out = []
    for prop, target in targets:
        if prop == "base_color" and getattr(node, "ends_a_line", False):  # as its line's colour goes, which holds the encoded
            out.append(Change(node, prop, _toward(target, r_of, through=(linear_to_srgb, srgb_to_linear)), destination=target))
            continue
        if prop in points and arc is not None and len(target) == 2:
            out.append(Change(node, prop, _toward_arc(target, r_of, arc), destination=target))
            continue
        numbers = all(isinstance(c, float) for c in target)
        tween = None
        if numbers and (count <= 1 or builder.lag_ratio == 0):
            tween = (_from_current(), target if len(target) > 1 else target[0], builder.rate_func)
        out.append(Change(node, prop, _toward(target, r_of), tween=tween, destination=target))
    return out


# The reads of a path's points a live view serves where its geometry is constant
# (`constant_points`): each runs the handle's class's own method on the view while the
# family's views serve their points; a read it reaches that is not served keeps its refusal.
CONSTANT_READS = ("get_start", "get_end", "get_anchors", "get_start_anchors", "get_end_anchors",
                  "get_anchors_and_handles", "get_vertices", "get_last_point", "get_nth_curve_points",
                  "get_first_handle", "get_last_handle", "get_center_of_mass")


class _ConstantRead:
    """A read of `CONSTANT_READS` on a view: the real handle's class's own method, run on
    the view while its family serves points; absent where that class has none (so Manim's
    idiom, `__getattr__`, answers as before)."""

    def __init__(self, name: str):
        self.name = name

    def __get__(self, view, cls=None):
        if view is None:
            return self
        name, own = self.name, getattr(type(view._real), self.name, None)
        if own is None:
            raise AttributeError(name)

        def read(*args, **kwargs):
            return CP.serve(view, name, lambda: own(view, *args, **kwargs))

        read.__code__ = read.__code__.replace(co_name=name)  # the method the author called, as refusals name it
        return read


for _name in CONSTANT_READS:
    setattr(_View, _name, _ConstantRead(_name))


def _points_read(self):
    prop = getattr(type(self._real), "points", None)
    if not isinstance(prop, property) or prop.fget is None:
        raise AttributeError("points")  # the class's own: Manim's idiom (`__getattr__`)
    return CP.serve(self, "points", lambda: prop.fget(self))


def _points_write(self, value) -> None:
    type(self._real).points.__set__(self, value)


_points_read.__code__ = _points_read.__code__.replace(co_name="points")
_View.points = property(_points_read, _points_write)


def _point_from_proportion(self, alpha):
    from .vmobject import VMobject

    own = getattr(type(self._real), "point_from_proportion")
    def read():
        if own is VMobject.point_from_proportion and CP.servable(self):
            return CP.point_from_proportion(self, alpha)
        return own(self, alpha)

    return CP.serve(self, "point_from_proportion", read)


_point_from_proportion.__code__ = _point_from_proportion.__code__.replace(co_name="point_from_proportion")
_View.point_from_proportion = _point_from_proportion


class _LiveView(_View):
    """`mob.live`: the handle read through the engine at each instant (AD6); its reads
    are expressions, never numbers, and it is not edited. `at_start(mob)` is this view
    with its reads captured."""

    def _refuse(self, *_args, **_kwargs):
        raise TypeError(f"{_caller_name()} edits {self!r}, which is a read of the engine's state: edit "
                        f"{self._real!r} itself (before the timeline), or write its `.animate` form on the timeline")

    _shift_own = _affine_own = _frame_edit = _set_members = _lower_to_node = _set_tracked = _set_number = _set_casts = _refuse_points = _refuse
    put_start_and_end_on = place_in = set_angle = _kernel_put_start_and_end_on = _kernel_set_angle = _refuse
    _set_stroke_form = _shines = _set_shine = _say_part = _refuse

    # `.live`'s reads of the engine, refused in a stepped bake's call when they run: a view made
    # before the call (a saved `m.live.get_center`) reads the source alone, around the call's edits
    def _in_call(self) -> None:
        if _IN_CALL and not self._vs.captured and (call := _stepping.CALL.get()) is not None:
            call.refuse_live(self._real)

    def _box(self, *args, **kwargs):
        self._in_call()
        return _View._box(self, *args, **kwargs)

    def _turned_box(self, *args, **kwargs):
        self._in_call()
        return _View._turned_box(self, *args, **kwargs)

    def _scene_groups(self, *args, **kwargs):
        self._in_call()
        return _View._scene_groups(self, *args, **kwargs)

    def _get_paint(self, *args, **kwargs):
        self._in_call()
        return _View._get_paint(self, *args, **kwargs)

    def _get_tracked(self, *args, **kwargs):
        self._in_call()
        return _View._get_tracked(self, *args, **kwargs)

    def _get_number(self, *args, **kwargs):
        self._in_call()
        return _View._get_number(self, *args, **kwargs)

    def _get_light(self):
        self._in_call()
        return _View._get_light(self)

    def _set_paint(self, name: str, value) -> None:
        self._refuse()

    def rotate(self, angle, axis=C.OUT, *, about_point=None, about_edge=None):
        self._refuse()

    def turn_to(self, turn, *, about_point=None, about_edge=None):
        self._refuse()

    @property
    def z_index(self):
        """`.live`'s: the handle's (its node's base). `at_start`'s: the node's, captured
        when the animation starts, as every read of it is."""
        node = self._real.node
        if self._vs.captured and node is not None:
            return node.read("z_index", 0, captured=True)
        return self._real.z_index

    @z_index.setter
    def z_index(self, value) -> None:
        self._refuse()

    @property
    def visible(self):
        """`.live`'s: what was authored. `at_start`'s: whether the node is drawn when the
        animation starts (its evaluated `visible`, captured), a boolean expression."""
        node = self._real.node
        if self._vs.captured and node is not None:
            return node.read("visible", 0, captured=True) > 0.5
        return self._real.visible

    @visible.setter
    def visible(self, value) -> None:
        self._refuse()

    def __repr__(self) -> str:
        return f"at_start({self._real!r})" if self._vs.captured else f"{self._real!r}.live"


class _Refusing(list):
    """A read-only view's record of edits: any write refuses, naming the view
    (`_LiveView._refuse`), whichever method reached it."""

    def __init__(self, view):
        super().__init__()
        self._view = view

    def _no(self, *_args, **_kwargs):
        self._view._refuse()

    append = extend = insert = __setitem__ = __delitem__ = __iadd__ = pop = remove = clear = _no


class _RefusingDict(dict):
    def __init__(self, view, items=()):
        super().__init__(items)
        self._view = view

    def _no(self, *_args, **_kwargs):
        self._view._refuse()

    __setitem__ = __delitem__ = setdefault = update = pop = popitem = clear = _no


def _drawn_below(node, top) -> bool:
    """Whether `node` is drawn inside `top`'s node (a strict descendant)."""
    n = node.parent if node is not None else None
    while n is not None:
        if n is top:
            return True
        n = n.parent
    return False


def _lin_add(a: Lin, v) -> Lin:
    e, c = split_constant(v)
    if e is None:
        return Lin(a.c + c, a.e)
    return Lin.of(add(a.value(), v))


def _lin_affine(a: Lin, k, about) -> Lin:
    """`k (a - about) + about`, for a constant or expression factor `k`."""
    if is_expr(k):
        return Lin.of(add(k * add(a.value(), -about), about))
    e, c = split_constant(about)
    if e is None:
        return Lin(k * (a.c - c) + c, None if a.e is None or k == 0 else (a.e if k == 1 else k * a.e))
    return Lin.of(add(k * add(a.value(), -about) if k != 1 else add(a.value(), -about), about))


def _extremum(boxes, dim: int, key) -> Lin:
    return _box_extremum(boxes, dim, key)


def scales_plainly(handle) -> bool:
    """Whether `handle`'s own `scale` is the plain map `x -> p + k (x - p)` of its family's
    points and nothing else: whether the `scale` its class resolves to carries the mark
    of one (`placement.plain_scale`, set where the kernel defines it). An override without
    the mark is not taken to be one, whatever it does (an arrow's keeps its tips' size;
    an author's may call `super().scale` and set the stroke, for some factors only).
    Where Manim builds a target with the subject's own `scale` (`put_start_and_end_on`, a
    spiral's), the target is one similarity of the family only where this holds."""
    return bool(getattr(getattr(type(handle), "scale", None), "plain_scale", False))


def _overridden(view, name: str):
    """The method `name` of the view's real class when it is not the kernel's (Placement's
    `put_start_and_end_on`) or V4's `Line` one, which the view's own form stands for: a
    subclass's override, which then runs on the view as any other method does."""
    from palladion.geometry.line import Line

    from .placement import Placement

    f = getattr(type(view._real), name, None)
    known = {getattr(Line, name, None), getattr(Placement, name, None)}
    return None if f is None or f in known else f


def _after_ends(view) -> Exception:
    last = "set(placement=...)" if any(op[0] == "pose" for op in view._ops) else "put_start_and_end_on` (or `set_angle)"
    return NotImplementedError(f"`.animate` moves, sizes or reads {view._real!r} after `{last}` in one chain: write that as an "
                               "animation of its own after this one")


def _builder_args(builder) -> list[str]:
    """The arguments of an `.animate(...)` builder as another animation takes them: its run
    time, its rate function and lag where they are not the defaults, and its arc (about OUT,
    the axis already folded into its sign) where it has one."""
    from palladion.rate import smooth

    from palladion.animation.pointwise import number_text, rate_name

    given = [f"run_time={number_text(builder.run_time)}"]
    if builder.rate_func is not smooth:  # by its name, else the same function passed again
        given.append(f"rate_func={rate_name(builder.rate_func) or 'rate_func'}")
    if builder.lag_ratio:
        given.append(f"lag_ratio={number_text(builder.lag_ratio)}")
    if getattr(builder, "_path_arc", None) is not None:  # the arc as Manim's builder resolved it, about OUT
        given.append(f"path_arc={builder._path_arc!r}")
    return given


def _rate_note(given) -> str:
    """The note a remedy adds where it passes the rate function it cannot name."""
    return ", rate_func being the rate function given to `.animate`" if "rate_func=rate_func" in given else ""


def _caller_name() -> str:
    """The SDK method the author called on the view."""
    from .handle import _authored_method

    return _authored_method()


def live(handle):
    """`handle.live`: its view through the engine (`_LiveView`)."""
    return _Views(captured=False).view(handle)


def at_start(handle):
    """`handle` as it stands when the animation starts: its reads are the engine's state
    at the start of the clip whose expression holds them (captured reads, AD7: what
    `.animate` reads), so an animation's `changes()` can read another handle where it
    stood when the animation began, whatever moves it during it. Its edits are refused,
    as `.live`'s are. Read outside a clip's expression it means nothing: hand its reads
    to a change."""
    return _Views(captured=True).view(handle)


class Always:
    """`a.always.next_to(b, UP)`, Manim's name for continuous anchoring: the method runs
    once, now, on `a` as a base edit, with each handle among its arguments read live
    (`b.live`), so `a` follows `b` at every instant. `a`'s own reads are its base: it
    keeps the offset from `b` that the method gives its base shape (Manim's updater
    re-reads `a` each frame, which differs only if something else also changes `a`),
    except a box that follows a value, which is read at each instant (`OWN_READS_LIVE`).

    It returns `a`, so it can stand where `a` is made: `label = Text("mass").always.next_to(ball)`.
    What follows in the chain is an edit like any other (`.shift(UP)` puts `a` that far from its
    place beside `b`); for a second thing to follow, write `.always` again."""

    def __init__(self, handle):
        self._handle = handle

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        method = getattr(self._handle, name)
        if name == "float_on":  # it says itself what follows, the waves and all that moves the thing on them
            return method
        views = _Views(captured=False)

        def update(*args, **kwargs):
            if at_line.plays(self._handle, lambda: at_line.always_item(self._handle, name, args, kwargs)):
                return self
            token = OWN_READS_LIVE.set(True)  # a box that follows a value is read at each instant here
            try:
                method(*[views.viewed(a) for a in args], **{k: views.viewed(v) for k, v in kwargs.items()})
            finally:
                OWN_READS_LIVE.reset(token)
            return self._handle

        update.__code__ = update.__code__.replace(co_name=name)  # read as the author's method (`_caller_name`)
        update._always = self._handle, name
        return update


# Manim's `.animate` names whose meaning is hidden state (`become`, `restore`, ...): each
# raises MANIM_IDIOM, naming the form (compat/).
idioms.install(AnimationBuilder, "animate")


def _fmt(components) -> str:
    """Components as numbers, or "a value not known at compile"."""
    if components is None:
        return "a value not known at compile"
    return "(" + ", ".join(f"{c:g}" for c in components) + ")"


__all__ = ["AnimationBuilder", "Always", "OWN_READS_LIVE", "FAMILY_METHODS", "at_start", "live"]
