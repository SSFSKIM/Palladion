"""The morph form (C3 AD8; V5 M3): what `ReplacementTransform` and its kin share.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim's `Transform.begin` aligns its subject with a copy of its target (`align_data`,
`family.py`), and `interpolate_submobject` moves each aligned member's points along
`path_func` and its style toward its partner's, the i-th of n members at Manim's
progress `get_sub_alpha(alpha, i, n)` (its `lag_ratio`). Here nothing is changed in
place: the animation owns one **morph node** per aligned pair (the core's `Morph`),
whose geometry and style the build bakes from the pair's source end at the start and
its target end at the end (aligned by Manim's rule, in the morph node's parent space),
and which the evaluator interpolates by `morph_progress`.

- **Clock.** The start and the end are those of the interval Manim begins the morph
  on: its own, or, for a member of a lagged group, the outermost group's, as
  `AnimationGroup.begin` begins every member at the group's start (AD5): the kernel's
  `Compiler.clock`. The pairs' progress is a tween of the member's progress on that
  clock, their opacity a change the group composes (which refuses a member's value
  reading live state, as a target end's node opacity written by a clip is read); the
  drawn node is on screen from the group's start to its end. So a source that moves between the group's start and the
  member's (another member of the group moving it) morphs from where it stood at the
  group's start, as Manim's does; while that member moves it, the drawn node shows it
  still (two members of a lagged group on one object: AD5's named difference).
- **Ends.** A pair's end is a leaf's node, or, for Manim's point of a member that faces
  members it does not have (`get_point_mobject`), a hidden node of one null curve at
  that member's centre in its style: the middle of its node's anchor box and its paint
  as the engine evaluates them, for an empty group the origin and the group's style. The
  points' nodes are the animation's own (a hidden group it brings on with the morph), so
  nothing of the morph is in a package that does not play it. A faded copy (Manim's
  repeated member) is the leaf's node at opacity 0 at that end.
- **Ends without control points.** A leaf drawn by a node with none (a layout container,
  whose items are the shapes; a surface, whose geometry the build makes) is refused at the
  author's line as `SUBJECT_GEOMETRY_UNAVAILABLE`, naming the form that builds: the items morphed item
  by item, or a fade. (An owner that carries its members, an in-world card, is refused as
  not yet supported: `_end_node`.) An end that another scene holds (an object it added),
  which presence leaves there, is refused once presence is done (`_check_placed`), naming
  the author's call with that end copied, a copy made for this scene.
- **What draws.** One pair is drawn by its morph node, keyed `<key>.morph`. Several are
  drawn by a group node keyed `<key>.morph` holding the pairs' nodes `<key>.morph.<i>`
  in Manim's order (also the form of one pair once `morph` has been read, or where an
  end is a point). The drawn node takes the paint slot and the `z_index` band of the
  handle the animation replaces at its start (`replaces`, AD5); each pair's node takes
  the `z_index` of its member on that side, which orders the pairs among themselves as
  Manim's flat sort of the family does.
- **Opacity.** The bake interpolates fill and stroke paint, not a node's own `opacity`.
  Manim's drawn alpha is one interpolation of each end's alpha (paint times what a fade
  left; 0 at a faded copy). Where an end's node opacity is not the constant 1, the
  pair's morph node's `opacity` is the factor that makes the product Manim's: exact
  where the two ends' node opacities are equal, where the paint alphas are, or where the
  fill and the stroke keep one ratio between the ends (always where one of them is 0 at
  both ends); elsewhere refused, naming the pair (two factors need the bake to carry each
  end's drawn alpha, V2's). The source end's node opacity is read at the start; the
  target end's must hold one value over the interval (a number, no writer beside it).
  Each end's paint alpha is the one the timeline holds when the morph starts, proved
  where an animation before it writes it (a `Write` ends at the authored value).

`morph` is the drawn handle, for a follower to read (`always(dot.next_to, t.morph, UP)`):
before the start it holds the source as captured at the start; after the end, the
morph at the rate function's final value, which is the target for every rate ending at
1 (with `there_and_back`, the source again); it is on screen only while the animation
plays. It is read only: nothing writes it.
"""

from __future__ import annotations

import os
from dataclasses import dataclass

import numpy as np

from palladion.animation._base import ManimAnimation
from palladion.core import Group as CoreGroup
from palladion.core import Morph, Path
from palladion.core.nodes import _Shape, Tracked
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import Mobject, own_nodes, read_only
from palladion.mobject.membership import _is_root, _top
from palladion.theme.constants import OUT
from palladion.timeline.animation import Change

from palladion.mobject import effects as _effects
from palladion.paint import node as _gradients

from .family import End, align, tree

_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")
_COMPONENTS = {"fill_color": 3, "stroke_color": 3}
STRAIGHT_PATH_THRESHOLD = 0.01  # Manim's: an arc below it is a straight path, whatever its axis


def child_key(key: str | None, role: str) -> str | None:
    """The key of a node an animation keyed `key` makes (Z4's `child_key`)."""
    return None if key is None else f"{key}.{role}"


def arc_about_out(path_arc, axis, what: str) -> float:
    """Manim's `path_along_arc(path_arc, axis)` as an arc about OUT, the plane's own: the
    engine's morph turns in its node's plane. An arc below Manim's threshold is a straight
    path whatever its axis; an arc about IN is the same arc reversed."""
    if abs(float(path_arc)) < STRAIGHT_PATH_THRESHOLD:
        return 0.0
    a = np.asarray(axis, dtype=float).reshape(-1)
    if a.shape != (3,) or not np.all(np.isfinite(a)):
        raise ValueError(f"{what}: path_arc_axis is a vector of 3 numbers, not {axis!r}")
    norm = float(np.linalg.norm(a))
    if norm == 0:  # Manim's normalize(axis, fall_back=OUT)
        return float(path_arc)
    if a[0] != 0 or a[1] != 0:
        raise NotImplementedError(f"{what}: an arc about {tuple(a)} leaves the plane; the morph's arc turns about OUT "
                                  "(or IN), in its node's plane")
    return float(path_arc) if a[2] > 0 else -float(path_arc)


class EndElsewhere(DiagnosticError, ValueError):
    """A morph's end that another scene holds (MANIM_FORM_UNSUPPORTED), at the animation's
    line; a ValueError too, as the wire's refusal of it was."""


@dataclass
class _Pair:
    """An aligned pair: its two ends, the nodes the bake reads for them, and its morph node."""

    source: End
    target: End
    source_node: object
    target_node: object
    node: Morph


class Morphing(ManimAnimation):
    """The morph form (the module's docstring). A subclass says which two families are
    aligned (`_families`), which handle the drawn node replaces at the start
    (`_replaced`) and which comes on in its place at the end (`_arriving`), and each
    pair's progress (`_progress`)."""

    def __init__(self, mobject, target_mobject, *, path_func=None, path_arc: float = 0, path_arc_axis=OUT,
                 path_arc_centers=None, **kwargs):
        what = type(self).__name__
        from palladion.timeline.animation import _handles_only

        _handles_only((target_mobject,), what)
        if path_func is not None:
            raise NotImplementedError(f"{what}: a path_func is Python run per frame; the engine's morph moves points "
                                      "straight or along an arc: give path_arc")
        if path_arc_centers is not None:
            raise NotImplementedError(f"{what}: path_arc_centers (Manim's path_along_circles) is not available; the "
                                      "engine's morph moves points straight or along an arc: give path_arc")
        super().__init__(mobject, **kwargs)
        self.target_mobject = target_mobject
        self.path_arc, self.path_arc_axis = path_arc, path_arc_axis
        self._arc = arc_about_out(path_arc, path_arc_axis, what)
        self._fresh()

    def _fresh(self) -> None:
        self._group: Mobject | None = None  # the group node that draws several pairs (or one, once `morph` is read)
        self._single: Mobject | None = None  # the morph node that draws one pair
        self._nodes: list[Morph] = []  # each pair's morph node, by index, kept across hand-overs
        self._points: Mobject | None = None  # the hidden group of the points' nodes, where an end is a point
        self._ghosts: dict = {}  # a point's node, by the handle it is the point of (None: an animation's group)
        self._between: list = []  # objects of the members' band between them in the scene's order (`_one_band`)
        self._read: dict = {}  # end node (its paint: (node, prop)) -> the number `changes` read for it (`_check_as`)
        self._compiler, self._held_at = None, None  # the compile asking, and the item that plays this (`_plan_as`)
        self._marked: list[Mobject] = []  # a read-only handle on each pair's node, which keeps its node's mark

    def _local_pairs(self):
        """Keep the drawing shell, not a previous export's pairs. Wrappers
        are shallow copies; no buffer below the shell may be shared."""
        if self._group is not None:
            # An earlier ordinary hand-over may have populated this shell.
            # The compile transaction restores its children on exit.
            shell = self._group.node
            for node in self._nodes:
                if node.parent is shell:
                    shell.children.remove(node)
                    node.parent = None
        self._nodes, self._marked, self._ghosts = [], [], {}
        self._single = None

    # -- what a subclass says --------------------------------------------------------
    def _families(self) -> list[tuple[End, End]]:
        """The aligned pairs (source end, target end), in Manim's order."""
        what = type(self).__name__
        return align(tree(self.mobject, what, self.site), tree(self.target_mobject, what, self.site), what)

    def _replaced(self):
        """The handle the drawn node replaces at the start (off screen there; the drawn
        node in its paint slot and `z_index` band)."""
        return self.mobject

    def _arriving(self):
        """The handle that comes on at the end, in the drawn node's paint slot."""
        return self.target_mobject

    def _subject(self, source: End, target: End) -> End:
        """The end of a pair on the side of the family Manim animates (whose member's
        `z_index` the pair's node takes)."""
        return source

    def _progress(self, p, index: int, count: int):
        """Pair `index` of `count`'s morph progress at linear progress `p`: its rate function
        of an argument the lag gives it. `_progress_bound` bounds what this returns, so a class
        that changes one changes the other."""
        return self.alpha(p, index, count)

    def _path_arc(self) -> float:
        return self._arc

    # -- the drawn handle ------------------------------------------------------------
    @property
    def morph(self) -> Mobject:
        """The handle that draws the morph (the module's docstring): read only."""
        if self._group is None:
            self._group = Mobject(CoreGroup(type_name="Morphs"))
            read_only(self._group, owner=self, why=self._why())
        return self._group

    def _why(self) -> str:
        """Why the morph's nodes are read only (READ_ONLY_HANDLE's message)."""
        return _WHY

    def _owner(self):
        """The item whose clips write the pairs' nodes: this animation, or the one that
        plays it as a part of itself."""
        return self

    def _stand(self) -> Mobject:
        return self._group if self._group is not None else self._single

    # -- the hand-over ---------------------------------------------------------------
    def _members_needed(self) -> list:
        """Both ends, drawn by their members: an equation's or a text's glyphs are its
        members with points, as Manim's glyph paths are, so the walk pairs glyphs (the
        hand-over declares them before any item prepares, `Item._members_needed`)."""
        return [h for h in (getattr(self, "mobject", None), getattr(self, "target_mobject", None)) if h is not None]

    def _set_up(self) -> list[_Pair]:
        what = type(self).__name__
        ends = self._families()
        pointed = any(e.point for pair in ends for e in pair)
        grouped = len(ends) > 1 or self._group is not None or pointed
        if grouped and self._group is None:
            self.morph  # noqa: B018 (made, read only)
        while len(self._nodes) < len(ends):
            self._nodes.append(Morph(_ANY, _ANY, during=None, path_arc=self._path_arc()))
        replaced = own_nodes([self._replaced()], what)
        band = replaced[0].base("z_index") if replaced else 0.0
        if grouped:
            self._one_band(replaced)
        if self._points is not None:  # the points of this hand-over only
            for g in list(self._points.node.children):
                self._points.node.children.remove(g)
                g.parent = None
        pairs = []
        for i, (s, t) in enumerate(ends):
            node = self._nodes[i]
            bare = [(side, e.handle) for side, e in (("source", s), ("target", t)) if _no_points(e)]
            if bare:
                raise self._refuse_no_points(bare)
            node.source, node.target = self._end_node(s), self._end_node(t)
            node.path_arc = self._path_arc()
            node.key = child_key(self.key, f"morph.{i}" if grouped else "morph")
            drawn = _drawn_node(s) if _drawn_node(s) is not None else _drawn_node(t)
            for attr in ("fill_rule", "join", "cap", "miter_limit"):  # the stroke the bake does not carry
                if drawn is not None and hasattr(drawn, attr):
                    setattr(node, attr, getattr(drawn, attr))
            blends = {m.blend for m in (_drawn_node(s), _drawn_node(t)) if m is not None}
            if len(blends) > 1:
                raise NotImplementedError(f"{what} at {self.site[0]}:{self.site[1]}: its shapes have different blend modes, "
                                          "and one shape that turns into another has one all through: give both the same, or "
                                          "fade from one to the other")
            node.blend = blends.pop() if blends else node.blend
            for part in _gradients.PARTS:
                _gradients.join(node, node.source, node.target, part, f"{what} at {self.site[0]}:{self.site[1]}",
                                self._made_seq)
            if grouped:  # its member's band, among the pairs
                node.z_index = _band(self._subject(s, t))
            pairs.append(_Pair(s, t, node.source, node.target, node))
        for node in self._nodes:  # every pair's node under the group, in order, and no other
            if node.parent is not None:
                node.parent.children.remove(node)
                node.parent = None
        del self._nodes[len(ends):]
        if self._group is not None:
            self._group.node.children[:] = [c for c in self._group.node.children if c.casts is None]
        self._cast = []  # (a stand-in that casts what the two ends do, the pair whose progress it follows)
        if grouped:
            g = self._group.node
            g.key = child_key(self.key, "morph")
            # What two objects cast is of the whole; what a collection's members cast is of each, given to one pair only
            # where a member, or the one shape at the other end, is in several.
            whole, cast = self.mobject.node is not None and self.target_mobject.node is not None, set()
            for i, (s, t) in enumerate(ends):
                stand = Mobject(self._nodes[i])
                if not whole or s.handle is not self.mobject and t.handle is not self.target_mobject:
                    pair = [None if id(h) in cast else h for h in (s.handle, t.handle)]
                    cast.update(map(id, (s.handle, t.handle)))
                    self._casting(stand, *pair, i)
                g.add(*stand.__dict__.get("_laid_under", ()), self._nodes[i], *stand.__dict__.get("_laid_over", ()))
            if whole:
                self._casting(self._group, self.mobject, self.target_mobject, 0)
            g.z_index = band  # the replaced handle's band: the slot passes a rank, not a band
        else:
            if self._single is None or self._single.node is not self._nodes[0]:
                self._single = Mobject(self._nodes[0])
            self._nodes[0].z_index = band
            self._casting(self._single, self.mobject, self.target_mobject, 0)
        self._mark_read_only()
        return pairs

    def _casting(self, stand, source, target, i: int) -> None:
        for name in ("_casts", "_joined", "_laid_under", "_laid_over"):
            stand.__dict__.pop(name, None)
        if stand.node is None:
            return
        _effects.join(stand, source, target)
        if "_casts" in stand.__dict__:
            _effects.tie(stand)
            self._cast.append((stand, i))

    def _mark_read_only(self) -> None:
        """Marks each pair's node read only, owned by the item that writes it (`_owner`),
        as the drawn group's is (`morph`): a clip that reaches a pair's node by the node
        itself, not through the group, is refused too (`read_only` marks a handle's own
        node and its family's, and the group's handle holds no pair as a member). A node
        already marked keeps its handle, which takes this owner. One pair drawn on its own
        is marked by the handle it draws through (`_single`, what `replaces` hands on), so an
        edit through that handle is refused as an edit of `morph` is."""
        from palladion.mobject.handle import read_only_node

        for node in self._nodes:
            single = self._single is not None and self._single.node is node
            h = self._single if single else read_only_node(node)
            if h is None:
                h = Mobject(node)
                self._marked.append(h)
            read_only(h, owner=self._owner(), why=self._why())

    def _one_band(self, replaced: list) -> None:
        """Refuses a replaced family drawn by scene objects (the root's children, or nodes
        on no parent yet) in different `z_index` bands: the drawn group node paints in one
        band among the scene's objects, so members on either side of another object's band
        would both move to one side of it. Inside an owner the band orders the owner's
        children only, and each pair's node keeps its member's."""
        self._between = []
        tops, seen = [], set()
        for n in replaced:
            while n.parent is not None and not _is_root(n.parent):  # up to a child of the root
                n = n.parent
            if id(n) not in seen:
                seen.add(id(n))
                tops.append(n)
        bands = []
        for n in tops:
            z = n.base("z_index")
            if not any(z is b or (isinstance(z, (int, float)) and isinstance(b, (int, float)) and z == b)
                       for b in bands):
                bands.append(z)
        if len(bands) > 1:
            raise NotImplementedError(
                f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {self._replaced()!r} draws its members in "
                f"{len(bands)} z_index bands ({', '.join(str(b) for b in bands)}), and the morph's drawn node paints "
                "in one band among the scene's objects, so members on either side of another object would both move "
                "to one side of it: morph each band separately (one morph per band's members, in an AnimationGroup), "
                "or give the members one z_index")
        roots = {id(n.parent): n.parent for n in tops if n.parent is not None and _is_root(n.parent)}
        if len(tops) > 1 and len(roots) == 1:  # members of the scene: drawn next to each other?
            order = list(next(iter(roots.values())).children)
            ids = {id(n) for n in tops}
            at = [i for i, n in enumerate(order) if id(n) in ids]
            self._between = [n for n in order[min(at):max(at) + 1]
                             if id(n) not in ids and _same_band(n, bands[0])]

    def _check_adjacent(self, compiler, item) -> None:
        """Refuses an object of the members' band drawn between them in the paint order when
        `item` starts (`_one_band` lists the candidates): the morph's drawn node paints in
        one slot, which would move the later members below it. Not an object `item` acts
        on itself (a part a matching fades), nor one an animation before it took off screen
        and none brought back."""
        own = {id(n) for n in item.subjects()}
        between = [n for n in self._between if id(n) not in own and not _taken_off(compiler, item, n)]
        if between:
            raise NotImplementedError(
                f"{type(item).__name__} at {item.site[0]}:{item.site[1]}: {self._replaced()!r} draws its members "
                f"with {between[0].key or type(between[0]).__name__} between them in the paint order, and the "
                "morph's drawn node paints in one slot, which would move the later members below it: morph each "
                "run of adjacent members separately (one morph per run, in an AnimationGroup), or add the members "
                "next to each other")

    def _check_thrown(self, compiler, item) -> None:
        """Refuses to have the drawn node stand for one whose picture a shadow on a wall or on the ground is of
        (`P.CastShadow`), which would be gone with it: a layer's picture has the drawn node in it."""
        if self._replaced() is self.target_mobject:  # a copy of the source: that stays
            return
        for n in own_nodes([self._replaced()], type(item).__name__):
            if any(s.node.parent is not None and not _taken_off(compiler, item, s.node) for s in _effects.thrown(n)):
                raise NotImplementedError(
                    f"{type(item).__name__} at {item.site[0]}:{item.site[1]}: a `P.CastShadow` is of {self._replaced()!r}, and "
                    "would be gone once that turns into another shape. Put the shape in a layer and make the shadow of that: "
                    "`man = P.Layer(shape)`, `P.CastShadow(man, ...)`")

    def _refuse_no_points(self, bare: list):
        """SUBJECT_GEOMETRY_UNAVAILABLE at the author's line for the ends of a pair
        (`(side, handle)`) drawn by a node with no control points, naming the form that
        builds for its kind: a tracker's value animated, the shapes they hold morphed one
        by one where a form of them applies, else a fade."""
        from palladion.animation._warp import NO_GEOMETRY, _value, shapes_form
        from palladion.core import Surface, Tracker
        from palladion.ir.diagnostics import DiagnosticError

        what = type(self).__name__
        tracker = next(((side, h) for side, h in bare if isinstance(h.node, Tracker)), None)
        forms = {side: shapes_form(h, side if h is self._end_root(side) else "x") for side, h in bare}
        empty = next(((side, h) for side, h in bare if forms[side] is None), None)
        if tracker is not None:
            side, h = tracker
            message = (f"its {side} {h!r} is a {h.node.type_name} node, which holds a value, not control points for "
                       f"the morph to interpolate; {_value(h)}")
        elif empty is not None:
            side, h = empty
            keeps = self._replaced() is not self.mobject  # TransformFromCopy keeps its source on screen
            form = ("fade the target in instead: FadeIn(target)" if keeps else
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

    def _end_root(self, side: str):
        return self.mobject if side == "source" else self.target_mobject

    def _end_node(self, end: End):
        """The node the bake reads for `end`: the leaf's own, or the point's. A morph's
        node is an end only as a `Transform`'s result (`results.Result`), held at its end
        (the build's held endpoint, V2's), which a source stands for after it (V3's lens)."""
        from .results import Result

        node = None if end.handle is None else end.handle.node
        held = isinstance(end.handle, Result)
        if node is not None and not held and (isinstance(node, Morph) or node.type_name == "Morphs"):
            raise NotImplementedError(f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {end.handle!r} draws "
                                      "a morph, and a morph's end cannot be one (the build's MORPH_ENDPOINT): "
                                      f"{_morph_end_form(node)}")
        if not end.point and isinstance(node, CoreGroup):
            raise NotImplementedError(
                f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {end.handle!r} draws its members' "
                "geometry through its own node (an owner that carries them, Manim's points of its own), which holds "
                "no control points the morph can interpolate: fade it into the target (FadeTransform), or make "
                "its members a VGroup, which morphs member by member")
        if not end.point:
            return node
        key = None if end.handle is None else id(end.handle)
        ghost = self._ghosts.get(key)
        if ghost is None:
            ghost = Path([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [[0.0, 0.0], [0.0, 0.0]], type_name="MorphPoint")
            self._ghosts[key] = ghost
            if _empty(end.handle):  # Manim's centre of no points, the origin, in the group's own style
                style = _style_of_group(end.handle)
                for prop in _PAINT:
                    setattr(ghost, prop, style[prop])
            else:  # the middle of the owner's anchor box and its paint, as they stand
                ghost.translation = tuple(0.5 * (node.read_box("anchor", c) + node.read_box("anchor", c + 3))
                                          for c in range(3))
                for prop in _PAINT:  # Manim's `match_style`
                    k = _COMPONENTS.get(prop, 1)
                    reads = tuple(node.read(prop, c) for c in range(k))
                    setattr(ghost, prop, reads if k > 1 else reads[0])
        hidden = self._hidden()
        if ghost.parent is None:
            hidden.node.add(ghost)
        return ghost

    def _hidden(self) -> Mobject:
        """The hidden group of the nodes the bake reads that nothing else puts on the
        scene (the points' nodes), made where needed; on screen with the morph, never
        drawn."""
        if self._points is None:
            self._points = Mobject(CoreGroup(type_name="MorphPoints"))
            self._points.node.visible = 0.0  # never drawn: the bake reads its nodes
        self._points.node.key = child_key(self.key, "points")
        return self._points

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new._fresh()  # each place on the timeline owns its morph nodes
        return new

    def _handles(self) -> list:
        own = [h for h in (self._group, self._single, self._points) if h is not None]
        return [*self.mobjects, self.target_mobject, *own]

    def _point_group(self) -> list:
        """The hidden group of this hand-over's points' nodes, where there is one."""
        return [self._points] if self._points is not None and self._points.node.children else []

    # -- presence (AD5) --------------------------------------------------------------
    def replaces(self):
        return [(self._stand(), self._replaced())]

    def introduces(self):
        return self._point_group()

    def introduces_at_end(self):
        return [] if self.remover else [(self._arriving(), self._stand())]

    def removes(self):
        return [self._stand(), *self._point_group()]

    # -- change (AD7, AD8) -----------------------------------------------------------
    def _write_clips(self, compiler, interval) -> None:
        self._write_clips_as(compiler, interval, self)

    def _write_clips_as(self, compiler, interval, item) -> None:
        """Each pair's clips on the clock Manim begins `item` on (`Compiler.clock`; `item`
        this animation or one that holds it): its morph node made over the clock's interval
        (the bake samples the ends at its start and its end), and its `morph_progress` a
        tween of the pair's progress there. Its opacity is a change (`changes`): its factor
        may read the source's node opacity captured at the start, which a tween's rate
        cannot hold."""
        from palladion import expr as X

        clock = compiler.clock(item)
        pairs = self._ready()
        n = len(pairs)
        for i, pr in enumerate(pairs):
            pr.node.during = clock.interval
            compiler.tween(pr.node, "morph_progress", start=0.0, to=1.0, during=clock,
                           rate=lambda p, i=i: X.lift(self._progress(p, i, n)))

    def changes(self) -> list[Change]:
        """Each pair's opacity, where it is not 1: `_opacity`'s factor at the pair's progress; and what its gradients
        hold, from the source's to the target's."""
        pairs = self._ready()
        n = len(pairs)
        out = []
        self._read = {}
        for stand, i in self._cast:
            for node, prop, a, b in _effects.joined(stand):
                out.append(Change(node, prop, lambda p, cur, i=i, a=a, b=b: tuple(
                    x + (y - x) * self._progress(p, i, n) for x, y in zip(a, b, strict=True))))
        for i, pr in enumerate(pairs):
            for part in _gradients.PARTS:
                for node, prop, a, b in _gradients.joined(pr.node, pr.source_node, pr.target_node, part):
                    out.append(Change(node, prop, lambda p, cur, i=i, a=a, b=b: tuple(
                        x + (y - x) * self._progress(p, i, n) for x, y in zip(a, b, strict=True))))
            factor = self._opacity_plan(pr, self._read)[0]
            if factor is None:
                continue

            def opacity(p, cur, i=i, factor=factor):
                return (factor(self._progress(p, i, n)),)

            out.append(Change(pr.node, "opacity", opacity))
        return out

    def _opacity(self, pr: _Pair):
        """None where the morph node's opacity stays 1 (both ends' node opacity the constant
        1, neither a faded copy); else `f(a)`, the morph node's opacity at pair progress
        `a`, so that what it draws is Manim's one interpolation of each end's drawn alpha
        (the module's docstring): with node opacities o and paint alphas X at the source
        (s) and the target (t) ends, `((1 - a)·o_s·X_s + a·o_t·X_t) / ((1 - a)·X_s + a·X_t)`
        for each of fill and stroke, one factor where they agree. Where they do not, the
        straight line of the two node opacities, exact where they are equal when the morph
        plays, which `_check` proves or refuses (one factor cannot draw both)."""
        return self._opacity_plan(pr)[0]

    def _plan(self, compiler) -> None:
        self._plan_as(compiler, self)

    def _plan_as(self, compiler, item) -> None:
        """Keeps the compile and the item that plays these pairs (this animation, or one
        that holds it), for `_node_opacity`'s `held` when the changes are written."""
        self._compiler, self._held_at = compiler, item

    def _opacity_plan(self, pr: _Pair, record: dict | None = None):
        """`(f, proof, dropped)`: `_opacity`'s factor, whether `_check` must prove the two
        ends' node opacities equal when the morph starts, and whether the factor leaves out
        the stroke for its authored width of 0 at both ends, which `_check` proves holds
        where the bake samples the ends. The paint alphas are the ends' as the timeline
        holds them when the morph starts (`_paint_alphas`)."""
        o_s, o_t = self._node_opacity(pr.source, True, record), self._node_opacity(pr.target, False, record)
        numbers = isinstance(o_s, float) and isinstance(o_t, float)
        if numbers and o_s == o_t:
            return (None if o_s == 1.0 else _Factor(lambda a, o=o_s: o, o_s, o_s)), False, False

        def line(a):
            return (1 - a) * o_s + a * o_t

        S, T = self._paint_alphas(pr.source, record), self._paint_alphas(pr.target, record, at_end=True)
        dropped = S is not None and T is not None and _unstroked(pr.source) and _unstroked(pr.target) \
            and (S[1] != 0 or T[1] != 0)
        if record is not None:
            record[("dropped", id(pr.node))] = dropped
        if dropped:
            S, T = (S[0], 0.0), (T[0], 0.0)  # a stroke of no width at both ends draws nothing
        line = _Factor(line, o_s, o_t)
        if S is not None and T is not None and S == T:  # one paint alpha: the straight line of the node opacities
            return line, False, dropped
        live = [] if S is None or T is None else [k for k in (0, 1) if S[k] != 0 or T[k] != 0]
        one = S is not None and T is not None and (len(live) < 2 or _one_ratio(S[0] * T[1], S[1] * T[0]))
        if not one:
            return line, True, dropped
        if not live:  # nothing painted at either end
            return line, False, dropped
        Xs, Xt = S[live[0]], T[live[0]]
        if Xs == 0:  # only the target end paints: its alpha, scaled by the paint the bake interpolates
            return _Factor(lambda a: o_t, o_t, o_t), False, dropped
        if Xt == 0:
            return _Factor(lambda a: o_s, o_s, o_s), False, dropped
        return _Factor(lambda a: ((1 - a) * o_s * Xs + a * o_t * Xt) / ((1 - a) * Xs + a * Xt), o_s, o_t, Xs, Xt), \
            False, dropped

    def _paint_alphas(self, end: End, record: dict | None = None, at_end: bool = False):
        """`_alphas` of `end` as the bake samples it (the source at the morph's start, the
        target at its end, `at_end`): a paint opacity a clip writes is the number the
        timeline holds there (`_held_at_sample`: a `Write` ended at the authored value, a
        `set_fill` at the value it sets), as far as the compile has written; None where that
        is not a number known at compile. `record` keeps each channel's read, keyed
        `(id(node), prop)` (`_UNKNOWN` where it is not a number), which `_check_as` proves is
        what the timeline holds."""
        c = self._compiler
        if c is None:
            return _alphas(end, None, record)
        return _alphas(end, lambda node, prop: _held_at_sample(c, node, prop, self._held_at, at_end), record)

    def _node_opacity(self, end: End, at_start: bool, record: dict | None = None):
        """An end's drawn node opacity as the morph reads it: 0 for a faded copy; else its
        node's times the owners' it is drawn inside (`_inherited`). Its node's: the
        authored number where no clip writes it (as far as the compile has written), the
        number the timeline holds when the morph starts where it proves one (`held`: a fade
        completed before it), else the source end's read at the start and the target end's
        read live. A writer beside the morph, or one before it written after these
        changes, is refused by `_check_as` (`record` keeps the numbers read)."""
        if end.faded:
            return 0.0
        node = _drawn_node(end)
        if node is None:
            return 1.0
        inherited = self._inherited(node, record)
        base = node.base("opacity")
        value = None
        if isinstance(base, (int, float)) and not _faded_by_clip(node):
            value = float(base)
        elif self._compiler is not None:
            held = self._compiler.held(node, "opacity", at=self._held_at)
            value = None if held is None else float(held[0])
        if value is not None:
            if record is not None:
                record[id(node)] = value
            return value * inherited
        if at_start:
            return node.read("opacity", captured=True) * inherited
        if not isinstance(base, (int, float)):
            raise NotImplementedError(
                f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: the node opacity of its target "
                f"{end.handle!r} follows an expression, which the morph would read at every frame while the build "
                "bakes the target where the morph ends: give it a number, or set it after the morph")
        return node.read("opacity") * inherited

    def _inherited(self, node, record: dict | None = None) -> float:
        """The product of the opacities of the owners `node` is drawn inside (the morph
        node is drawn at the top, so it carries them itself): numbers no clip writes, or
        that the timeline holds when the morph starts (`held`, a fade completed before
        it); else refused. `record` keeps each owner's number for `_check_as`."""
        held = None
        if self._compiler is not None:
            def held(n):
                return self._compiler.held(n, "opacity", at=self._held_at)
        got = _ancestors_opacity(node, held, record)
        if got is None:
            self._refuse_inherited()
        return got

    def _refuse_inherited(self):
        raise NotImplementedError(
            f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: an end of the morph is drawn inside an owner "
            "whose opacity follows an expression, or a clip beside the morph, which the morph node, drawn at the top, "
            "cannot inherit: give the owner a constant opacity while it morphs (fade it before or after), or fade the "
            "owner's members")

    def _check(self, compiler) -> None:
        """After emission: a writer of an end's node opacity that overlaps the morph is
        refused (the morph reads the source end's opacity at its start and the target
        end's at its end, and what a writer beside it leaves in between is not what
        Manim draws); so, where the factor reads the ends' paint alphas (`_opacity`), is a
        writer of one beside the morph, or one before it whose value the timeline does not
        prove at its start (`_check_paint`)."""
        self._check_as(compiler, self)

    def _check_placed(self, compiler) -> None:
        """Once presence is done: an end that another scene holds is refused (`_placed_as`)."""
        self._placed_as(compiler, self)

    def _placed_as(self, compiler, item) -> None:
        """`_check_placed` for the timeline's item `item`, which plays these pairs. An end
        whose node another scene holds (an object it added, which presence does not take:
        a node is drawn by the one scene whose tree holds it) is refused at the item's
        line, naming the author's call with that end copied (`x.copy()`, a copy made for
        this scene, which builds as a source nothing adds does). Asked once presence has
        placed every node, on the tree the wire writes, so no scene whose morphs' ends are
        all on it is refused; a pair whose morph node is not on it is not written."""
        root = compiler.core.root
        for pr in self._ready():
            if _top(pr.node) is not root:
                continue
            for role, node, end in (("source", pr.source_node, pr.source), ("target", pr.target_node, pr.target)):
                top = _top(node)
                if top is root or not _is_root(top):
                    continue
                what, h = type(item).__name__, self._end_root(role)
                verb = "from" if role == "source" else "into"
                named = repr(h) if end.handle is h or end.handle is None else f"{end.handle!r}, a part of {h!r}"
                form = _copied_form(item.site, what, role)
                raise EndElsewhere(
                    "MANIM_FORM_UNSUPPORTED",
                    f"{what} morphs {verb} {named}, which another scene added: a node is drawn by the one scene "
                    f"whose tree holds it, so this scene's morph cannot morph {verb} it. Write {form}, which morphs "
                    f"{verb} a copy made for this scene, or morph {verb} an object of this scene", *item.site[:2])

    def _check_as(self, compiler, item) -> None:
        """`_check` for the timeline's item `item`, which plays these pairs (this
        animation, or one that holds it)."""
        self._check_adjacent(compiler, item)
        self._check_thrown(compiler, item)
        writers, before = compiler.writers, compiler.before
        what, site = type(item).__name__, item.site
        seen: set[int] = set()
        for pr in self._ready():
            for role, end in (("source", pr.source), ("target", pr.target)):
                node = _drawn_node(end)
                if node is None or id(node) in seen:
                    continue
                seen.add(id(node))
                owner = node.parent
                while owner is not None and not _is_root(owner):  # the owners it is drawn inside
                    for w in writers(owner, "opacity"):
                        if w is item or before(item, w):
                            continue  # after the morph: it changes nothing the morph drew
                        h = compiler.held(owner, "opacity", at=item) if before(w, item) else None
                        if h is None or float(h[0]) != self._read.get(id(owner)):
                            self._refuse_inherited()  # beside it, or written after the number read
                    owner = owner.parent
                for w in writers(node, "opacity"):
                    if w is item or before(item, w):
                        continue
                    if not before(w, item):
                        raise NotImplementedError(
                            f"{what} at {site[0]}:{site[1]}: {type(w).__name__} changes its {role}'s opacity "
                            "while it plays; a morph's opacity changing during it is not supported yet. Fade before "
                            f"the morph, or fade the result after it: {compiler.put_in_order(item, w)}")
                    if id(node) in self._read:  # the number its changes read: is it what the timeline holds?
                        held = compiler.held(node, "opacity", at=item)
                        if held is None or float(held[0]) != self._read[id(node)]:
                            raise NotImplementedError(
                                f"{what} at {site[0]}:{site[1]}: {type(w).__name__} changes its {role}'s opacity "
                                "before it and is written after it on the timeline, so the morph took that opacity "
                                "to be its authored value: write the fade before the morph in the timeline's order")
                unknown = role == "target" and not (end.faded or end.point)
                if unknown and compiler.held(node, "opacity", at=item) is None:
                    raise NotImplementedError(
                        f"{what} at {site[0]}:{site[1]}: the morph blends toward its target's opacity, read at each "
                        "instant, and the target's opacity is not a number known at compile (it follows an "
                        "expression, or a clip whose end is not one), so it may move while the morph plays. Give "
                        "the target a constant opacity, or fade the result after the morph")
            factor, proof, dropped = self._opacity_plan(pr)
            if factor is None or _equal_when_it_starts(compiler, item, pr):
                continue  # one node opacity at both ends: the paint does not enter the factor
            for at_end, end in ((False, pr.source), (True, pr.target)):  # the paint the factor read is held
                node = _drawn_node(end)
                if node is not None:
                    for prop in ("fill_opacity", "stroke_opacity"):
                        self._check_paint(compiler, item, end, node, prop, at_end)
            dropped = self._read.get(("dropped", id(pr.node)), dropped)  # what the changes' factor took
            if dropped:
                failing = []  # every end whose width is not proved 0: each is named, with all its writers
                for at_end, end in ((False, pr.source), (True, pr.target)):
                    node = _drawn_node(end)
                    if node is None or not node.clips("stroke_width"):
                        continue
                    held, updater = _sample_proof(compiler, node, "stroke_width", item, at_end)
                    if held is None or not _no_width(float(held[0])):
                        failing.append((end, node, updater))
                if failing:
                    who, remedy = _width_blame(compiler, [(n, u) for _, n, u in failing], item)
                    whose = (f"the stroke of {failing[0][0].handle!r} has" if len(failing) == 1 else
                             f"the strokes of {failing[0][0].handle!r} and {failing[1][0].handle!r} have")
                    raise NotImplementedError(
                        f"{what} at {site[0]}:{site[1]}: {whose} no width as authored, and {who} "
                        f"{'it' if len(failing) == 1 else 'them'} a width the build cannot prove back to 0 where the "
                        "morph samples it; across ends of different opacity (Manim's faded copy of a repeated member, "
                        "or a fade) the morph draws Manim's opacity from the fill alone only where neither end's "
                        f"stroke has a width: {remedy}")
            if proof:
                S, T = self._paint_alphas(pr.source), self._paint_alphas(pr.target)
                raise NotImplementedError(
                    f"{what} at {site[0]}:{site[1]}: {pr.source.handle!r} morphs into {pr.target.handle!r}, whose "
                    "node opacities differ when it starts, or are not proved equal (a fade, or Manim's faded copy of "
                    "a repeated member, at 0), and whose fill and stroke opacities keep no one ratio "
                    f"({_ratio_text(S, T)}): the morph node's one opacity cannot draw Manim's alpha of both (that "
                    "needs the bake to carry each end's drawn alpha). Give the two families the same number of "
                    "members, fade before or after the morph to full opacity, or give the ends fill and stroke "
                    "opacities in one proportion")
            self._check_overshoot(compiler, pr, factor, item)

    def _check_paint(self, compiler, item, end: End, node, prop: str, at_end: bool = False) -> None:
        """Where the ends' node opacities differ, the factor (`_opacity`) is computed from
        each end's paint alpha where the bake samples it: every clip on `node.prop` passes
        where the timeline proves the value there to be the one the factor read
        (`_held_at_sample`: an animation ended before the morph, a `Write` at the authored
        value, an updater's steps starting after the sample), and an animation that starts
        no earlier than the morph ends. One beside the morph, or a value not proved, is
        refused, naming the one remedy that builds whatever the change: the animation (or
        the updater) after the morph."""
        what, site = type(item).__name__, item.site
        words = prop.replace("_", " ")
        earlier = []
        for w in compiler.writers(node, prop):
            if w is item or compiler.before(item, w):
                continue  # after the morph: it changes nothing the morph drew
            if not compiler.before(w, item):
                raise NotImplementedError(
                    f"{what} at {site[0]}:{site[1]}: {_named(w)} changes the {words} of {end.handle!r} while the "
                    f"morph plays, and across ends of different opacity (Manim's faded copy of a repeated member, "
                    f"or a fade) the morph draws Manim's opacity from each end's {words} where it samples it: play "
                    f"{_named(w, the=True)} after the morph: {compiler.put_in_order(item, w)}")
            earlier.append(w)
        if not earlier and not node.clips(prop):
            return
        held, updater = _sample_proof(compiler, node, prop, item, at_end)
        read = self._read.get((id(node), prop), _UNKNOWN)
        if held is not None and read is not _UNKNOWN and float(held[0]) == read:
            return
        who, remedy = _blame(earlier, updater)
        if held is None or read is _UNKNOWN:
            fact = (f"{who} changes the {words} of {end.handle!r} before the morph, to a value the build cannot read "
                    "as a number where the morph samples it (one known only as the scene renders, an updater's, or "
                    "one of animations that are not played one after another)")
        else:
            fact = (f"{who} changes the {words} of {end.handle!r} before the morph and is written after it on the "
                    f"timeline, so the morph took the {words} to be {read:g} where the timeline holds "
                    f"{float(held[0]):g}")
        raise NotImplementedError(
            f"{what} at {site[0]}:{site[1]}: {fact}; across ends of different opacity (Manim's faded copy of a "
            f"repeated member, or a fade) the morph draws Manim's opacity from that {words}: {remedy}")

    def _check_overshoot(self, compiler, pr: _Pair, factor, item) -> None:
        """The morph node's opacity is drawn clamped to 0..1; where the pair's progress
        leaves 0..1 (a rate function past its end, `ease_out_back`) its factor can need more
        than 1 (or less than 0), or a pole of its own, to draw Manim's alpha, which the
        renderer cannot. Across ends of different opacity the rate function must be one of
        the library's whose computed values a test proves within a bound for every argument
        a pair's clock can give it (`LIBRARY_RATES`, `morph/tests/rate_proof.py`): any other
        is refused by name. Where that bound, through this morph's progress
        (`_progress_bound`), passes 0 or 1 (by rounding: within 2^-30), the factor must stay
        within 0..1, with no tolerance, over the whole excursion, pole included (a node
        opacity read live has no range: refused). Each refusal names the rates proved within
        0..1 exactly (`EXACT_RATES`), which need no such check."""
        if factor is None:
            return
        what, site = type(item).__name__, item.site
        morph = f"the morph of {pr.source.handle!r} into {pr.target.handle!r}"
        across = ("across ends of different opacity (Manim's faded copy of a repeated member, or a fade), where "
                  "Manim's alpha needs the morph node's opacity outside 0 to 1 wherever the progress leaves 0 to 1, "
                  "which the renderer clamps")
        remedy = (f"give the morph one of the library's rate functions the build proves within 0 and 1 exactly, "
                  f"{', '.join(EXACT_RATES)}, or ends of one opacity, under which any rate function builds (families "
                  "of the same number of members, at one node opacity when it plays)")
        name = _library_name(self.rate_func)
        if name is None:
            raise NotImplementedError(
                f"{what} at {site[0]}:{site[1]}: its rate function {_rate_named(self.rate_func)} is not one of the "
                f"library's rate functions the build proves within 0 to 1 for every pair, as the renderer computes "
                f"them, and {morph} reads it {across}: {remedy}")
        lo, hi = self._progress_bound(*LIBRARY_RATES[name])
        for a, b in ((1.0, hi), (lo, 0.0)):
            if a >= b:
                continue
            got = factor.range(a, b)
            if got is None or not (0.0 <= got[0] and got[1] <= 1.0):
                reach = ("a node opacity of its ends read as the scene renders" if got is None and
                         not factor.numbers() else "the pole or the range of its opacity there")
                raise NotImplementedError(
                    f"{what} at {site[0]}:{site[1]}: its rate function {name} computes the progress of {morph} "
                    f"from {lo!r} to {hi!r} as the renderer rounds it, and between {a!r} and {b!r} {reach} takes "
                    f"the morph node's opacity outside 0 to 1, {across}: {remedy}")

    def _progress_bound(self, lo: float, hi: float) -> tuple[float, float]:
        """The pair's progress (`_progress`) bounded, its rate function's computed values
        bounded by [lo, hi] for every argument: the rate's value itself."""
        return lo, hi


# The library's rate functions (`palladion.rate`) a test proves, as the renderer computes them,
# within a bound for every argument a pair's clock can give them (`morph/tests/rate_proof.py`):
# exactly 0..1, or that widened by 2^-30 where rounding may take them past an end. A morph
# across ends of different opacity takes one of these; a refusal names them. Not here: those
# whose values leave 0..1 (the `back` and `elastic` eases, `running_start`, `wiggle`), the
# `expo` eases (a power whose exponent varies, which the proof does not take), and
# `ease_out_circ`, whose root of 1 - pow(t - 1, 2) at t = 0 is defined only where pow(-1, 2)
# is exactly 1, which no C library contract gives.
_D = 2.0 ** -30
LIBRARY_RATES = {
    **{name: (0.0, 1.0) for name in (
        "linear", "smooth", "slow_into", "double_smooth", "there_and_back", "there_and_back_with_pause",
        "lingering", "ease_in_sine", "ease_in_out_sine", "ease_in_quad", "ease_out_quad", "ease_in_out_quad",
        "ease_in_cubic", "ease_out_cubic", "ease_in_out_cubic", "ease_in_quart", "ease_out_quart",
        "ease_in_out_quart", "ease_in_quint", "ease_out_quint", "ease_in_out_quint", "ease_in_circ",
        "ease_in_out_circ", "ease_in_bounce", "ease_out_bounce", "ease_in_out_bounce")},
    **{name: (-_D, 1.0 + _D) for name in (
        "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "exponential_decay",
        "ease_out_sine")},
}


# Those proved within 0..1 exactly: no excursion to check, so they build across any ends; a
# refusal names these.
EXACT_RATES = tuple(n for n, bound in LIBRARY_RATES.items() if bound == (0.0, 1.0))


def _library_name(rate) -> str | None:
    """The name `rate` has in `LIBRARY_RATES`, where it is that library function itself."""
    from palladion import rate as R

    return next((n for n in LIBRARY_RATES if getattr(R, n) is rate), None)


def _rate_named(rate) -> str:
    name = getattr(rate, "__name__", None)
    return repr(rate) if not name or name == "<lambda>" else name


class _Factor:
    """`_opacity`'s factor `f(a)`, the morph node's opacity at pair progress `a`:
    `((1 - a)·o_s·X_s + a·o_t·X_t) / ((1 - a)·X_s + a·X_t)` (the straight line of the node
    opacities where `X_s` = `X_t`, a constant where the node opacities are equal), called
    through the expression it is written as (`fn`, the changes' and the wire's), with its
    range over an interval of `a` (`range`) for `_check_overshoot`."""

    def __init__(self, fn, o_s, o_t, xs: float = 1.0, xt: float = 1.0):
        self.fn, self.o_s, self.o_t, self.xs, self.xt = fn, o_s, o_t, xs, xt

    def __call__(self, a):
        return self.fn(a)

    def numbers(self) -> bool:
        """Whether both node opacities are numbers here (not read live)."""
        return all(isinstance(v, (int, float)) for v in (self.o_s, self.o_t))

    def range(self, lo: float, hi: float):
        """`(min, max)` of `f` over [lo, hi]; None where a node opacity is not a number here
        (read live) or the interval holds a pole. `f` is a ratio of two straight lines, so
        monotone on each side of its pole: its range is its values at the ends (a pole a
        rounding away outside the interval leaves them huge and of either sign)."""
        if not self.numbers():
            return None
        if self.xs != self.xt:
            pole = self.xs / (self.xs - self.xt)
            if lo <= pole <= hi:
                return None
        try:
            ends = float(self.fn(lo)), float(self.fn(hi))
        except (ZeroDivisionError, TypeError, ValueError, OverflowError):
            return None
        return min(ends), max(ends)


def _blame(earlier: list, updater: bool) -> tuple[str, str]:
    """`(who, remedy)` for a channel the morph cannot prove where it samples an end: the
    updater where its clips are why (`_sample_proof`), else the last animation written
    before the morph, each moved after the morph (which leaves the channel's value there
    the one before it)."""
    if updater or not earlier:
        return "an updater", "add the updater after the morph"
    return _named(earlier[-1]), f"play {_named(earlier[-1], the=True)} after the morph"


def _width_blame(compiler, ends: list, item) -> tuple[str, str]:
    """`(who gives, remedy)` for the stroke widths the morph cannot prove 0 where it samples
    its ends (`ends`, each `(node, updater)`: every failing end at once): every animation
    before or beside the morph whose writes of an end's width do not end at 0 whatever they
    start from (a `Write` ends at the authored 0: not named), and the updater where its
    clips reach a sample (`_sample_proof`), each moved after the morph. Moving them all
    leaves each width the authored 0 there; Manim then draws the strokes of no width during
    the morph and the widths from those animations on, as here."""
    updater = any(u for _, u in ends)
    earlier, seen = [], set()
    for node, node_updater in ends:
        recs = getattr(compiler, "written", {}).get((id(node), "stroke_width"), [])

        def to_zero(w, recs=recs) -> bool:
            got = [end for leaf, by, end, _ in recs if leaf is w or w in by]
            try:
                return bool(got) and all(end is not None and all(_no_width(float(v)) for probe in ((0.0,), (1.0,))
                                                                 for v in end(probe)) for end in got)
            except (TypeError, ValueError, ArithmeticError, AttributeError):
                return False
        mine = [w for w in compiler.writers(node, "stroke_width") if w is not item and not compiler.before(item, w)]
        if not node_updater and all(to_zero(w) for w in mine):
            to_zero = None  # none proved at fault on this end (writers the order leaves unproved): every one moved
        for w in mine:
            if id(w) not in seen and (to_zero is None or not to_zero(w)):
                seen.add(id(w))
                earlier.append(w)
    named: dict[str, int] = {}
    for w in earlier:
        place = f"{_named(w, the=True)} at {os.path.basename(str(w.site[0]))}:{w.site[1]}"
        named[place] = named.get(place, 0) + 1
    plays = [p if k == 1 else p.replace("the ", f"the {k} ", 1).replace(" at ", "s at ", 1) for p, k in named.items()]
    if not plays:
        return "an updater gives", "add the updater after the morph"
    listed = " and ".join([", ".join(plays[:-1]), plays[-1]] if len(plays) > 1 else plays)
    if updater:
        return (f"an updater and {listed} give", f"play {listed} after the morph, and add the updater after it")
    many = len(plays) > 1 or any(k > 1 for k in named.values())
    return f"{listed} {'give' if many else 'gives'}", f"play {listed} after the morph"


def _named(w, the: bool = False) -> str:
    """An animation as its author wrote it: "the `.animate` chain", else its class."""
    from palladion.mobject.animate import AnimationBuilder

    if isinstance(w, AnimationBuilder):
        return "the `.animate` chain"
    return f"the {type(w).__name__}" if the else type(w).__name__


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


def _morph_end_form(node) -> str:
    """What to morph instead of a morph's drawn node: a `Transform`'s source, which stands
    for its results after the play (AD15); another morph's target, which stands where it
    ends."""
    from palladion.mobject.handle import read_only_by, read_only_node

    from .transform import Transform

    h = read_only_node(node)
    owner = None if h is None else read_only_by(h)[0]
    if isinstance(owner, Transform):
        return "morph its source, which stands for its results after the play (Transform(a, c))"
    return "morph from that morph's target, which stands where it ends"


def _no_points(end: End) -> bool:
    """Whether `end` is a leaf drawn by a node with no control points that no refusal of
    `_end_node` names (a layout container, a surface): the build would refuse it late."""
    node = None if end.point or end.handle is None else end.handle.node
    return node is not None and not isinstance(node, (_Shape, CoreGroup))


# The ends of a morph node before the hand-over names them.
_ANY = CoreGroup(type_name="MorphEnd")


def _drawn_node(end: End):
    """The node whose paint and opacity an end is: the leaf's own (a point's owner's),
    None for a point of a group with no node."""
    return None if end.handle is None or _empty(end.handle) else end.handle.node


def _empty(handle) -> bool:
    """Whether `handle` is a group with no points and no members (Manim's point of it is
    at the origin, in the group's style)."""
    return handle is None or (not handle._has_own_points() and not handle.submobjects)


def _style_of_group(handle) -> dict:
    """The paint of `handle`'s point where it has no points (Manim's `match_style` of a
    group: its own style; a group the animation makes, `VGroup()`'s)."""
    from palladion.mobject import VGroup, VMobject

    scratch = VMobject()
    scratch.match_style(VGroup() if handle is None else handle)
    return {prop: scratch.node.base(prop) for prop in _PAINT}


def _band(end: End):
    """The `z_index` of an end's member: its node's; Manim's point's is 0."""
    if end.point or end.handle is None or end.handle.node is None:
        return 0.0
    return end.handle.node.base("z_index")


_UNKNOWN = object()  # a channel the morph read and found not a number known at compile

# What the morph node's one opacity can draw is decided to within this bound (relative on the
# ratio of fill and stroke, absolute on a stroke's width): Manim 0.20.1's `get_sub_alpha` ends a lagged last member at
# 0.9999999999999999 (lag 0.2 over three: 1.4 - 0.4), so the release's own paint after a `Write`
# is 1e-16 off the authored value (a half fill is 0.4999999999999999 where the stroke is 0.5), and
# its outline's width is 1e-16 off 0. The bound is used only by the representability checks (one
# ratio of fill and stroke, a stroke of no width); the values held are compared bit for bit.
DRAWABLE_BOUND = 1e-12


def _one_ratio(x: float, y: float) -> bool:
    """Whether the cross products `x` = S_fill·T_stroke and `y` = S_stroke·T_fill are equal
    to within `DRAWABLE_BOUND`, relative: fill and stroke keep one ratio between the ends."""
    return abs(x - y) <= DRAWABLE_BOUND * max(abs(x), abs(y))


def _no_width(w: float) -> bool:
    """Whether a stroke's width is 0 to within `DRAWABLE_BOUND`."""
    return abs(w) <= DRAWABLE_BOUND


def _paint_of(end: End, prop: str):
    """An end's paint `prop` as the bake reads it: a point of an empty group's, its style;
    a `Transform`'s result's, what its morph holds at its end (`results.Result.paint`);
    else its node's authored value (a number, or an expression)."""
    from .results import Result

    if isinstance(end.handle, Result):
        return end.handle.paint(prop)
    if end.point and _empty(end.handle):
        return _style_of_group(end.handle)[prop]
    return end.handle.node.base(prop)


def _alphas(end: End, held=None, record: dict | None = None):
    """(fill, stroke) paint opacity of an end: each as the bake reads it as authored
    (`_paint_of`), or, where a clip written so far writes its node's, what `held(node,
    prop)` proves the timeline holds (without `held`, the authored number; a `Transform`'s
    result's is what its morph holds at its end, which no clip of the node writes); None
    where either follows an expression or is not proved. `record` keeps each channel on its
    own, keyed `(id(node), prop)`: its number, or `_UNKNOWN`."""
    from .results import Result

    if end.point and _empty(end.handle):
        style = _style_of_group(end.handle)
        return (float(style["fill_opacity"]), float(style["stroke_opacity"]))
    node = end.handle.node
    result = isinstance(end.handle, Result)
    out = []
    for prop in ("fill_opacity", "stroke_opacity"):
        x = _paint_of(end, prop)
        if not isinstance(x, (int, float)):
            x = None
        elif held is not None and not result and node.clips(prop):
            h = held(node, prop)
            x = None if h is None else h[0]
        if record is not None:
            record[(id(node), prop)] = _UNKNOWN if x is None else float(x)
        out.append(None if x is None else float(x))
    return None if None in out else tuple(out)


def _held_at_sample(compiler, node, prop: str, item, at_end: bool = False):
    """The components `node.prop` holds where the bake samples a morph's end (its start for
    the source; its end for the target, `at_end`), from every clip on the node; None where
    the value there is not proved (`_sample_proof`)."""
    return _sample_proof(compiler, node, prop, item, at_end)[0]


def _sample_proof(compiler, node, prop: str, item, at_end: bool = False):
    """`(held, updater)`: `held` as `_held_at_sample` answers it, `updater` whether what
    leaves it unproved is an updater's clip. `held` is the compile's `held` where its
    record holds every clip; else, where each clip the record does not hold (an updater's
    steps and holds, which are written outside it) is proved by the solved frames to start
    after that sample, the same fold over the recorded clips alone. Where an unrecorded
    clip starts at or before the sample, or the frames do not place one, the value is not
    proved, and the updater is why."""
    clips, recs = node.clips(prop), getattr(compiler, "written", {}).get((id(node), prop), [])
    if len(clips) == len(recs):
        return compiler.held(node, prop, at=item), False
    from palladion.animation.bake import _frames

    try:
        first, last = _frames(compiler, item, f"{type(item).__name__} at {item.site[0]}:{item.site[1]}")
        # the source with the steps at its start applied; the target in the left limit of its end
        # (morph_bake.cpp's sample instants): a clip starting at the target's sample does not reach it
        def late(f0):
            return f0 >= last if at_end else f0 > first
        n_late = sum(1 for c in clips if late(_frames(compiler, c.interval, f"a clip of {prop}")[0]))
        n_recorded = sum(1 for leaf, *_ in recs if late(_frames(compiler, leaf, type(leaf).__name__)[0]))
    except Exception:  # noqa: BLE001 -- a clip the frames do not place: the value is not proved
        return None, True
    if n_late - n_recorded != len(clips) - len(recs):
        return None, True  # an unrecorded clip at or before the sample: its value there is not known here
    return _held_recorded(compiler, node, prop, item), False


def _held_recorded(compiler, node, prop: str, item):
    """`Compiler.held` over the compile's recorded clips of `node.prop` alone (the base,
    then the end of each recorded clip the tree proves to end before `item` starts, in that
    order); None where a recorded clip is not ordered against `item` or the others, or its
    end is not a number."""
    from palladion.timeline.compile import _numbers

    components = getattr(type(node), prop).components
    value = _numbers(node.base(prop), components)
    if value is None:
        return None
    before = []
    for leaf, by, end, _ in compiler.written.get((id(node), prop), []):
        if leaf is item or by == (item,):
            continue
        if compiler.before(leaf, item):
            before.append((leaf, end))
        elif not compiler.before(item, leaf):
            return None
    for i, (a, _) in enumerate(before):
        for b, _ in before[i + 1:]:
            if a is not b and not compiler.before(a, b) and not compiler.before(b, a):
                return None
    before.sort(key=lambda r: sum(1 for o in before if o[0] is not r[0] and compiler.before(o[0], r[0])))
    for _, end in before:
        if end is None:
            return None
        try:
            value = _numbers(end(value), components)
        except (TypeError, ValueError, AttributeError, ArithmeticError):
            return None
        if value is None:
            return None
    return value


def _unstroked(end: End) -> bool:
    """Whether an end's stroke width is the authored number 0."""
    w = _paint_of(end, "stroke_width")
    return isinstance(w, (int, float)) and w == 0


def _ratio_text(S, T) -> str:
    if S is None or T is None:
        return "one of them follows an expression"
    return f"fill {S[0]} to {T[0]}, stroke {S[1]} to {T[1]}"


def _equal_when_it_starts(compiler, item, pr: _Pair) -> bool:
    """Whether the timeline proves the pair's two node opacities equal numbers when `item`
    starts (`Compiler.held`; a faded copy's is 0)."""
    def held(end):
        if end.faded:
            return (0.0,)
        node = _drawn_node(end)
        if node is None:
            return (1.0,)
        h = (1.0,) if _opaque(node) else compiler.held(node, "opacity", at=item)
        inherited = _ancestors_opacity(node, lambda n: compiler.held(n, "opacity", at=item))
        return None if h is None or inherited is None else (float(h[0]) * inherited,)

    s, t = held(pr.source), held(pr.target)
    return s is not None and t is not None and tuple(map(float, s)) == tuple(map(float, t))


def _taken_off(compiler, item, node) -> bool:
    """Whether an animation the timeline ends before `item` starts takes `node` off screen,
    and none ordered after it and before `item` brings it back."""
    from palladion.mobject.handle import family_nodes
    from palladion.timeline.animation import Animation

    def holds(handles) -> bool:
        hs = [h for h in handles if h is not None]
        return bool(hs) and any(n is node for n in family_nodes(hs, type(item).__name__))

    off, on = [], []
    for a in compiler.items:
        if not isinstance(a, Animation) or a is item or not compiler.before(a, item):
            continue
        if holds(a.removes()):
            off.append(a)
        if holds([*a.introduces(), *(h for h, _ in a.introduces_at_end())]):
            on.append(a)
    return any(not any(compiler.before(r, i) for i in on) for r in off)


def _same_band(node, band) -> bool:
    z = node.base("z_index")
    return z is band or (isinstance(z, (int, float)) and isinstance(band, (int, float)) and z == band)


def _ancestors_opacity(node, held=None, record: dict | None = None) -> float | None:
    """The product of the opacities of the nodes that hold `node` below the scene's root:
    a number no clip writes, or what `held(n)` proves where a clip does; None where one
    follows an expression, or a clip nothing proves."""
    out, n = 1.0, node.parent
    while n is not None and not _is_root(n):
        base = n.base("opacity")
        if not isinstance(base, (int, float)) or isinstance(base, bool):
            return None
        value = float(base)
        if _faded_by_clip(n):
            h = None if held is None else held(n)
            if h is None:
                return None
            value = float(h[0])
        if record is not None:
            record[id(n)] = value
        out *= value
        n = n.parent
    return out


def _faded_by_clip(node) -> bool:
    """Whether a clip written so far writes `node`'s opacity (the property then reads as
    the core's `Tracked`)."""
    return isinstance(node.opacity, Tracked)


def _opaque(node) -> bool:
    """Whether `node`'s own opacity is the constant 1 as far as the compile has written:
    its authored base 1 and no clip of it (a fade). A writer beside the morph is refused
    by `_check`."""
    base = node.base("opacity")
    return isinstance(base, (int, float)) and base == 1 and not _faded_by_clip(node)


_WHY = ("it draws a morph, which the animation that owns it writes: animate the target after the play, or the "
        "source before it")


__all__ = ["Morphing", "arc_about_out", "child_key"]
