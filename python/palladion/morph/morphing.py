"""What `Transform`, `ReplacementTransform` and their kin share: which leaf goes into which, and how far it is.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim's `Transform.begin` aligns its subject with a copy of its target (`align_data`, `family.py`), and
`interpolate_submobject` moves each aligned member's points along `path_func` and its style toward its partner's, the
i-th of n at the progress `get_sub_alpha(alpha, i, n)`. Here the object that is on the screen afterwards draws each pair
inside itself, an outline the build captures from the two ends (`timeline/shapes.py`, which writes it).

- **Ends.** A leaf as it stands when the animation begins, its own drawing or what an earlier change of shape left it
  with; a faded copy of one, for a side with fewer members; a point in the middle of a collection with none. The target of
  a `ReplacementTransform`, which is on the screen afterwards, is taken as it stands at the end, so one that follows a
  value ends on it.
- **In a lagged group** it begins with the group, as `AnimationGroup.begin` begins every member at the group's start
  (AD5): the kernel's `Compiler.clock`.
- **Refused at the author's line:** a leaf whose node has no control points (a layout container, whose items are the
  shapes; a surface, whose geometry the build makes), naming the form that builds; an end that another scene holds.
"""

from __future__ import annotations

import numpy as np

from palladion.animation._base import ManimAnimation
from palladion.core import Group as CoreGroup
from palladion.core.nodes import _Shape
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.membership import _is_root, _top
from palladion.theme.constants import OUT

from .family import End, align, tree

STRAIGHT_PATH_THRESHOLD = 0.01  # Manim's: an arc below it is a straight path, whatever its axis


def child_key(key: str | None, role: str) -> str | None:
    """The key of a node an animation keyed `key` makes (Z4's `child_key`)."""
    return None if key is None else f"{key}.{role}"


def arc_about_out(path_arc, axis, what: str) -> float:
    """Manim's `path_along_arc(path_arc, axis)` as an arc about OUT, the plane's own. An arc below Manim's threshold is a
    straight path whatever its axis; an arc about IN is the same arc reversed."""
    if abs(float(path_arc)) < STRAIGHT_PATH_THRESHOLD:
        return 0.0
    a = np.asarray(axis, dtype=float).reshape(-1)
    if a.shape != (3,) or not np.all(np.isfinite(a)):
        raise ValueError(f"{what}: path_arc_axis is a vector of 3 numbers, not {axis!r}")
    norm = float(np.linalg.norm(a))
    if norm == 0:  # Manim's normalize(axis, fall_back=OUT)
        return float(path_arc)
    if a[0] != 0 or a[1] != 0:
        raise NotImplementedError(f"{what}: an arc about {tuple(a)} leaves the plane; the points go along an arc about "
                                  "OUT (or IN), in the plane")
    return float(path_arc) if a[2] > 0 else -float(path_arc)


def _within(p, a: float, b: float):
    """How far progress `p` is through its share from `a` to `b`."""
    from palladion import expr as X

    q = (p - a) / (b - a)
    return min(max(q, 0.0), 1.0) if isinstance(q, (int, float)) else X.clip(q, 0.0, 1.0)


class EndElsewhere(DiagnosticError, ValueError):
    """An end that another scene holds (MANIM_FORM_UNSUPPORTED), at the animation's line; a ValueError too, as the wire's
    refusal of it was."""


class NoOutline(DiagnosticError, NotImplementedError):
    """An end whose node carries its members' geometry, with no outline of its own (SUBJECT_GEOMETRY_UNAVAILABLE)."""


class Morphing(ManimAnimation):
    """The form (the module's docstring), as `ReplacementTransform` has it: the target draws the change, in the source's
    place. A subclass says which two families are aligned (`_families`) and each pair's progress (`_progress`)."""

    _translation_offset = True  # its way adds to a place that follows a value
    _changes_shape = True
    _stays = False  # whether the object that changes keeps the outline (a `Transform`)
    _takes_up = False  # whether a part that an earlier change of the object left as nothing may have a part in this one
    _moves = True  # whether its place goes the way there, as one move (`shapes.Shapes._way`)
    _repaints = True  # whether it takes the target's paint too
    _stays_there = False  # whether the object changes where it stands, wherever it goes meanwhile (`become(b, match_center=True)`)
    as_one: bool | None = False  # whether the two go as one shape; None: where one of them is a picture, which has no parts
    same: tuple = ()

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, **kwargs):
        what = type(self).__name__
        from palladion.timeline.animation import _handles_only

        _handles_only((target_mobject,), what)
        if path_func is not None:
            raise NotImplementedError(f"{what}: a path_func is Python run per frame; the engine moves points straight or "
                                      "along an arc: give path_arc")
        if path_arc_centers is not None:
            raise NotImplementedError(f"{what}: path_arc_centers (Manim's path_along_circles) is not available; the "
                                      "engine moves points straight or along an arc: give path_arc")
        super().__init__(mobject, **kwargs)
        self.target_mobject = target_mobject
        self.path_arc, self.path_arc_axis = path_arc, path_arc_axis
        self._arc = arc_about_out(path_arc, path_arc_axis, what)

    # -- what a subclass says --------------------------------------------------------
    def _families(self, tree) -> list[tuple[End, End]]:
        """The aligned pairs (source end, target end), in Manim's order; `tree(handle)`: a family as this animation finds it."""
        source, self._aligned = tree(self.mobject), tree(self.target_mobject)
        return align(source, self._aligned, type(self).__name__)

    def _drawn_by(self):
        """The handle that draws the change: the one on the screen afterwards."""
        return self.target_mobject

    def _progress(self, p, index: int, count: int, when=None):
        """Pair `index` of `count`'s progress at linear progress `p`: its rate function of an argument the lag gives it.
        `when`: a share of the play of its own (`End.when`), which it keeps to where the play has no lag and ends at
        the target."""
        if when is not None and self.lag_ratio == 0 and self._arrives():
            back = self.reverse_rate_function
            p = _within(1 - p if back else p, *when)
            p = 1 - p if back else p
        return self.alpha(p, index, count)

    def _arrives(self) -> bool:
        return float(self.alpha(1.0)) == 1.0

    def _path_arc(self) -> float:
        return self._arc

    # -- the hand-over ---------------------------------------------------------------
    def _members_needed(self) -> list:
        """Both ends, drawn by their members: an equation's or a text's glyphs are its
        members with points, as Manim's glyph paths are, so the walk pairs glyphs (the
        hand-over declares them before any item prepares, `Item._members_needed`)."""
        return [h for h in (getattr(self, "mobject", None), getattr(self, "target_mobject", None)) if h is not None]

    def _handles(self) -> list:
        return [*self.mobjects, self.target_mobject]

    # -- presence (AD5) --------------------------------------------------------------
    def replaces(self):
        return [(self.target_mobject, self.mobject)]

    def _carriers(self) -> list:
        """What holds drawings of the object beside its leaves (`shapes._Drawings`): all of them of one that draws nothing (a `VGroup()`)."""
        shape = self.__dict__.get("_shape")
        return [] if shape is None else [*shape.carriers]

    def _out_of(self, end: bool = False) -> dict:
        """The node each node of what replaces, as the play begins or at its `end`, comes out of, by its id: it lies
        where that one lay."""
        from palladion.timeline.shapes import leaf_of

        shape = self.__dict__.get("_shape")
        if shape is None or end != (shape.drawer == "source" and not self._stays):
            return {}
        its = ((p.node if not end else leaf_of(p.target), leaf_of(p.source)) for p in shape.pairs if p.own)
        return {id(n): leaf for n, leaf in its if n is not None and leaf is not None}

    def introduces(self):
        return self._carriers()

    def removes(self):
        return [*(self.mobjects if self.remover else ()), *([] if self._stays else self._carriers())]

    # -- the compile -------------------------------------------------------------------
    def _plan(self, compiler) -> None:
        self._plan_as(compiler, self)

    def _plan_as(self, compiler, item) -> None:
        """Gives the nodes their drawings, for the timeline's `item`: this animation, or the one that holds it."""
        if self._goes_as_one():
            return self._plan_as_one(compiler, item)
        what = type(item).__name__
        if not self._stays and not self._keeps_source() and (n := self.mobject.node) is not None and n.group_part != fb.Part.Content:
            at, how = ("what a layer shows inside", "clip") if n.group_part == fb.Part.Clip else ("what a layer shows through", "mask")
            raise NotImplementedError(
                f"{what} at {item.site[0]}:{item.site[1]}: {self.mobject!r} is {at} (`{how}=`), and another object doesn't come to be "
                f"that by taking its place: `Transform(layer.{how}, y)` gives it another shape")
        self._aligned = None  # the family of what draws it, aligned, where what comes after finds it so
        ends = self._families(lambda h: compiler.shapes.tree(item, h, what, item.site, gone=self._takes_up and h is self.mobject))
        self._check_ends(compiler, item, ends)
        beside = not self._stays and compiler.shapes.beside(item)
        self._shape = compiler.shapes.plan(
            item, self, ends, stays=self._stays, drawer="source" if self._stays or beside else "target",
            handle=self.mobject if beside else self._drawn_by(), tree=None if beside else self._aligned)

    def _goes_as_one(self) -> bool:
        if self.as_one is not None:
            return self.as_one
        from palladion.mobject.picture import ImageMobject

        stack = [self.mobject, self.target_mobject]  # (a text that has not declared its letters has none that is a picture)
        while stack and not isinstance(stack[-1], ImageMobject):
            stack += vars(stack.pop()).get("_submobjects", ())
        self.as_one = bool(stack)  # for good: what a later line puts into one of the two changes nothing of this
        return self.as_one

    def _plan_as_one(self, compiler, item) -> None:
        from palladion.core import Tracker
        from palladion.timeline.as_one import One

        if self.lag_ratio:
            raise ValueError(f"{type(self).__name__}: one shape has no parts that go one after the other: leave out lag_ratio=, or as_one=")
        root = compiler.core.root
        for role, h in (("source", self.mobject), ("target", self.target_mobject)):
            for n in (m.node for m in h._carriers()):
                if (top := _top(n)) is not root and _is_root(top):
                    self._refuse_elsewhere(item, role, End(h))
        beside = not self._stays and compiler.shapes.beside(item)
        clock = compiler.clock(item)
        item._moved = {}  # `animation.moved` of what it writes
        compiler.item_of.setdefault(id(clock.interval), compiler.lens.played(item))
        progress = Tracker(type_name="Progress")
        progress.site, progress.value = item.site, (0.0, 0.0)
        source = self._stays or beside
        self._shape = One(item, self, clock, self._stays, "source" if source else "target", progress, shapes=compiler.shapes,
                          handle=self.mobject if source else self.target_mobject)
        self._shape.plan()

    def _check_ends(self, compiler, item, ends) -> None:
        for pair in ends:
            if bare := [(side, e.handle) for side, e in zip(("source", "target"), pair) if _no_points(e)]:
                raise self._refuse_no_points(list({id(h): (side, h) for side, h in bare}.values()))
        root = compiler.core.root
        for pair in ends:
            for role, end in zip(("source", "target"), pair):
                node = None if end.handle is None else end.handle.node
                if node is None:
                    continue
                if not end.point and isinstance(node, CoreGroup):
                    from palladion.animation._warp import NO_GEOMETRY

                    raise NoOutline(
                        NO_GEOMETRY, f"{type(item).__name__}: {end.handle!r} draws its members' geometry through its own "
                        "node, which holds no control points to move: take the two over as one shape (as_one=True), fade it into the target (FadeTransform), or make "
                        "its members a VGroup, which goes member by member", *item.site[:2])
                if (top := _top(node)) is not root and _is_root(top):
                    self._refuse_elsewhere(item, role, end)

    def _refuse_elsewhere(self, item, role: str, end: End) -> None:
        """A node is drawn by the one scene whose tree holds it: an end of another scene is refused at the item's line,
        naming the author's call with that end copied."""
        what, h = type(item).__name__, self._end_root(role)
        verb = "from" if role == "source" else "into"
        named = repr(h) if end.handle is h or end.handle is None else f"{end.handle!r}, a part of {h!r}"
        form = _copied_form(item.site, what, role)
        raise EndElsewhere(
            "MANIM_FORM_UNSUPPORTED",
            f"{what} morphs {verb} {named}, which another scene added: a node is drawn by the one scene "
            f"whose tree holds it, so this scene cannot morph {verb} it. Write {form}, which morphs "
            f"{verb} a copy made for this scene, or morph {verb} an object of this scene", *item.site[:2])

    def _refuse_no_points(self, bare: list):
        """SUBJECT_GEOMETRY_UNAVAILABLE at the author's line for the ends of a pair
        (`(side, handle)`) drawn by a node with no control points, naming the form that
        builds for its kind: a tracker's value animated, the shapes they hold morphed one
        by one where a form of them applies, else a fade."""
        from palladion.animation._warp import NO_GEOMETRY, _value, shapes_form
        from palladion.core import Copies, Surface, Tracker
        from palladion.ir.diagnostics import DiagnosticError

        what = type(self).__name__
        tracker = next(((side, h) for side, h in bare if isinstance(h.node, Tracker)), None)
        forms = {side: None if isinstance(h.node, Copies) else shapes_form(h, side if h is self._end_root(side) else "x") for side, h in bare}
        empty = next(((side, h) for side, h in bare if forms[side] is None), None)
        if tracker is not None:
            side, h = tracker
            message = (f"its {side} {h!r} is a {h.node.type_name} node, which holds a value, not control points for "
                       f"the morph to interpolate; {_value(h)}")
        elif empty is not None:
            side, h = empty
            form = ("fade the target in instead: FadeIn(target)" if self._keeps_source() else
                    "fade from one to the other instead: AnimationGroup(FadeOut(source), FadeIn(target))")
            if isinstance(h.node, Surface) and h.node.mesh is None:
                made = "whose geometry the build makes, with no control points"
            elif h.submobjects:
                made = "which holds no shapes with control points"
            else:
                made = "which has no control points"
            message = f"its {side} {h!r} is a {h.node.type_name} node, {made} for the morph to interpolate; {form}"
        else:
            one = len(bare) == 1
            names = " and ".join(f"its {side} {h!r}" for side, h in bare)
            kinds = " and ".join(dict.fromkeys(h.node.type_name for _, h in bare))
            given = [f"{forms[side]} as the {side}" if h is self._end_root(side) else
                     f"{forms[side]} in its place, x being {h!r}" for side, h in bare]
            nested = any(not forms[side].endswith(".submobjects)") for side, _ in bare)
            how = "the shapes they hold instead, shape by shape" if nested else "the items instead, item by item"
            message = (f"{names} {'is a' if one else 'are'} {kinds} node{'' if one else 's'} holding items, with no "
                       f"control points of {'its' if one else 'their'} own for the morph to interpolate; morph {how}: "
                       f"give {' and '.join(given)}")
        return DiagnosticError(NO_GEOMETRY, f"{what}: {message}.", *self.site)

    def _keeps_source(self) -> bool:
        return False

    def _end_root(self, side: str):
        return self.mobject if side == "source" else self.target_mobject

    def _writes_own_clips(self) -> bool:
        return True  # a clock of its own, on which its outlines are captured (`Compiler.clock`)


def _copied_form(site, what: str, role: str) -> str:
    """The remedy for an end another scene holds: the call to `what` the author wrote at
    `site` with that end copied (`authored.call_with`); where calls on its line differ, the
    end they share copied in place of it; else the form with a stand-in."""
    from palladion.timeline.authored import call_with, copied, copied_text

    index, keyword = (0, "mobject") if role == "source" else (1, "target_mobject")
    _, form, arg = call_with(site, what, index, keyword, copied)
    if form is not None:
        return f"`{form}`"
    if arg is not None:
        return f"`{copied_text(arg)}` in place of `{arg}` as its {role}"
    return f"`{what}(...)` with a copy of its {role}, `x.copy()`, in place of it (x being its {role})"


def _no_points(end: End) -> bool:
    """Whether `end` is a leaf drawn by a node with no control points (a layout container, a surface)."""
    node = None if end.point or end.handle is None else end.handle.node
    return node is not None and not isinstance(node, (_Shape, CoreGroup))


__all__ = ["Morphing", "arc_about_out", "child_key", "tree"]
