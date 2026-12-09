"""The morph form (C3 AD8; V5 M3): what `ReplacementTransform` and its kin share.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim's `Transform.begin` aligns its subject with a copy of its target (`align_data`,
`family.py`), and `interpolate_submobject` moves each aligned member's points along
`path_func` and its style toward its partner's, the i-th of n members at Manim's
progress `get_sub_alpha(alpha, i, n)` (its `lag_ratio`). Here nothing is changed in
place: the animation owns one **morph node** per aligned pair (the core's `Morph`),
whose geometry and style the build bakes from the pair's source end at the animation's
start and its target end at its end (aligned by Manim's rule, in the morph node's
parent space), and which the evaluator interpolates by `morph_progress`.

- **Ends.** A pair's end is a leaf's node, or, for Manim's point of a member that faces
  members it does not have (`get_point_mobject`), a hidden node of one null curve at
  that member's centre, in its style (read live), held under its node so it moves with
  it. A faded copy (Manim's repeated member) is the leaf's node with the paint's
  opacity taken to 0 at that end through the morph node's opacity: exact where the fill
  and the stroke keep one ratio of opacity between the two ends (always where one of
  them is 0 at both ends, or both ends paint alike); otherwise refused, naming the pair.
- **What draws.** One pair is drawn by its morph node, keyed `<key>.morph`. Several are
  drawn by a group node keyed `<key>.morph` holding the pairs' nodes `<key>.morph.<i>`
  in Manim's order (also the form of one pair once `morph` has been read). The drawn
  node takes the paint slot and the `z_index` band of the handle the animation
  replaces at its start (`replaces`, AD5).
- **Opacity.** The bake holds fill and stroke paint, not a node's own `opacity`; where
  an end's node opacity is not the constant 1 (a fade cut short), the pair's morph node's
  `opacity` runs from the source end's (captured at the start) to the target end's, on
  the pair's progress, times the faded copy's ratio where there is one.
- **Interval.** Each morph node's interval is the animation's own (`_write_clips`), a
  lagged group's member included: its source is sampled at the member's start, where
  Manim's group begins every member, and so copies every source, at the group's start.
  The two differ only where the source changes between the two instants.

`morph` is the drawn handle, for a follower to read (`always(dot.next_to, t.morph, UP)`):
before the start it holds the source as sampled at the start, after the end the target
as sampled at the end, and it is on screen only while the animation plays. It is read
only: nothing writes it.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from palladion.animation._base import ManimAnimation
from palladion.core import Group as CoreGroup
from palladion.core import Morph, Path
from palladion.ir import schema_fb as fb
from palladion.mobject.handle import Mobject, family_nodes
from palladion.theme.constants import OUT
from palladion.timeline.animation import Change

from .family import End, align, point_center, tree

_PAINT = ("fill_color", "fill_opacity", "stroke_color", "stroke_opacity", "stroke_width")
_COMPONENTS = {"fill_color": 3, "stroke_color": 3}


def child_key(key: str | None, role: str) -> str | None:
    """The key of a node an animation keyed `key` makes (Z4's `child_key`)."""
    return None if key is None else f"{key}.{role}"


def arc_about_out(path_arc, axis, what: str) -> float:
    """Manim's `path_along_arc(path_arc, axis)` as an arc about OUT, the plane's own: the
    engine's morph turns in its node's plane. An arc about IN is the same arc reversed."""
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
        self._ghosts: dict[int, Path] = {}  # a point's node, by the id of the node it is held under

    # -- what a subclass says --------------------------------------------------------
    def _families(self) -> list[tuple[End, End]]:
        """The aligned pairs (source end, target end), in Manim's order."""
        return align(tree(self.mobject), tree(self.target_mobject), type(self).__name__)

    def _replaced(self):
        """The handle the drawn node replaces at the start (off screen there; the drawn
        node in its paint slot and `z_index` band)."""
        return self.mobject

    def _arriving(self):
        """The handle that comes on at the end, in the drawn node's paint slot."""
        return self.target_mobject

    def _progress(self, p, index: int, count: int):
        """Pair `index` of `count`'s morph progress at linear progress `p`."""
        return self.alpha(p, index, count)

    def _path_arc(self) -> float:
        return self._arc

    # -- the drawn handle ------------------------------------------------------------
    @property
    def morph(self) -> Mobject:
        """The handle that draws the morph (the module's docstring): read only."""
        if self._group is None:
            self._group = Mobject(CoreGroup(type_name="Morphs"))
            _read_only(self._group, self)
        return self._group

    def _stand(self) -> Mobject:
        return self._group if self._group is not None else self._single

    # -- the hand-over ---------------------------------------------------------------
    def _set_up(self) -> list[_Pair]:
        what = type(self).__name__
        ends = self._families()
        grouped = len(ends) > 1 or self._group is not None
        if grouped and self._group is None:
            self.morph  # noqa: B018 (made, read only)
        while len(self._nodes) < len(ends):
            self._nodes.append(Morph(_ANY, _ANY, during=None, path_arc=self._path_arc()))
        replaced = family_nodes([self._replaced()], what)
        band = replaced[0].base("z_index") if replaced else 0.0
        pairs = []
        for i, (s, t) in enumerate(ends):
            node = self._nodes[i]
            node.source, node.target = self._end_node(s), self._end_node(t)
            node.path_arc = self._path_arc()
            node.key = child_key(self.key, f"morph.{i}" if grouped else "morph")
            drawn = _drawn_node(s)
            for attr in ("fill_rule", "join", "cap", "miter_limit"):  # the stroke the bake does not carry
                if hasattr(drawn, attr):
                    setattr(node, attr, getattr(drawn, attr))
            pairs.append(_Pair(s, t, node.source, node.target, node))
        for node in self._nodes:  # every pair's node under the group, in order, and no other
            if node.parent is not None:
                node.parent.children.remove(node)
                node.parent = None
        del self._nodes[len(ends):]
        if grouped:
            g = self._group.node
            g.key = child_key(self.key, "morph")
            g.add(*self._nodes)
            g.z_index = band  # the replaced handle's band: the slot passes a rank, not a band
        else:
            if self._single is None or self._single.node is not self._nodes[0]:
                self._single = Mobject(self._nodes[0])
            self._nodes[0].z_index = band
        for pr in pairs:
            self._fade_ratio(pr)  # refused here, at the hand-over, where a faded copy cannot be drawn
        return pairs

    def _end_node(self, end: End):
        """The node the bake reads for `end`: the leaf's own, or the point's."""
        node = end.handle.node
        if isinstance(node, Morph) or node.type_name == "Morphs":
            raise NotImplementedError(f"{type(self).__name__} at {self.site[0]}:{self.site[1]}: {end.handle!r} draws "
                                      "a morph, and a morph's end cannot be one (the build's MORPH_ENDPOINT): morph "
                                      "from that morph's target, which stands where it ends")
        if not end.point:
            return node
        ghost = self._ghosts.get(id(node))
        try:
            cx, cy = point_center(end.handle)
        except (TypeError, ValueError, AttributeError):
            raise NotImplementedError(f"{type(self).__name__}: {end.handle!r} faces members it does not have, which "
                                      "Manim grows from a point at its centre, and its points are not numbers "
                                      "Python holds (an expression path, or a node whose geometry is the "
                                      "build's): give both families the same members") from None
        if ghost is None:
            ghost = Path([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [[cx, cy], [cx, cy]], type_name="MorphPoint")
            ghost.visible = 0.0  # never drawn: the bake reads it
            self._ghosts[id(node)] = ghost
        else:
            ghost.points = np.array([cx, cy, cx, cy], dtype=np.float64)
        for prop in _PAINT:  # Manim's `match_style`: its owner's paint as it stands
            k = _COMPONENTS.get(prop, 1)
            reads = tuple(node.read(prop, c) for c in range(k))
            setattr(ghost, prop, reads if k > 1 else reads[0])
        if ghost.parent is None:
            node.add(ghost)
        return ghost

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new._fresh()  # each place on the timeline owns its morph nodes
        return new

    def _handles(self) -> list:
        own = [h for h in (self._group, self._single) if h is not None]
        return [*self.mobjects, self.target_mobject, *own]

    # -- presence (AD5) --------------------------------------------------------------
    def replaces(self):
        return [(self._stand(), self._replaced())]

    def introduces(self):
        return ()

    def introduces_at_end(self):
        return [] if self.remover else [(self._arriving(), self._stand())]

    def removes(self):
        return [self._stand()]

    # -- change (AD7, AD8) -----------------------------------------------------------
    def _write_clips(self, compiler, interval) -> None:
        for pr in self._ready():
            pr.node.during = interval

    def changes(self) -> list[Change]:
        pairs = self._ready()
        n = len(pairs)
        out = []
        for i, pr in enumerate(pairs):
            def progress(p, cur, i=i):
                return (self._progress(p, i, n),)

            out.append(Change(pr.node, "morph_progress", progress))
            ratio = self._fade_ratio(pr)
            src, tgt = _drawn_node(pr.source), _drawn_node(pr.target)
            varies = not (_opaque(src) and _opaque(tgt))
            if not varies and ratio is None:
                continue
            start = src.read("opacity", captured=True) if varies else None  # the source end's, at the start
            end = tgt.read("opacity") if varies else None  # the target end's, held from the left limit of the end

            def opacity(p, cur, i=i, start=start, end=end, ratio=ratio, varies=varies):
                a = self._progress(p, i, n)
                v = (1 - a) * start + a * end if varies else 1.0
                return (v if ratio is None else v * ratio(a),)

            out.append(Change(pr.node, "opacity", opacity))
        return out

    def _fade_ratio(self, pr: _Pair):
        """None where neither end is a faded copy; else the factor `f(a)` the morph node's
        opacity takes so that what it draws at progress `a` is Manim's: the bake
        interpolates each paint opacity from the source end's S to the target end's T,
        where Manim's faded end is 0. One factor serves the fill and the stroke only where
        they keep one ratio between the ends; elsewhere refused."""
        sf, tf = pr.source.faded, pr.target.faded
        if not sf and not tf:
            return None
        if sf and tf:
            return lambda a: 0.0
        what = type(self).__name__
        src, tgt = _drawn_node(pr.source), _drawn_node(pr.target)
        S = [src.base("fill_opacity"), src.base("stroke_opacity")]
        T = [tgt.base("fill_opacity"), tgt.base("stroke_opacity")]
        if not all(isinstance(v, (int, float)) for v in (*S, *T)):
            raise NotImplementedError(f"{what}: a faded copy of {(pr.source if sf else pr.target).handle!r} (Manim "
                                      "repeats a member of the family with fewer) needs its paint opacities as "
                                      "numbers; they follow expressions")
        live = [k for k in (0, 1) if S[k] != 0 or T[k] != 0]
        if len(live) == 2 and S[0] * T[1] != S[1] * T[0]:
            raise NotImplementedError(
                f"{what}: {pr.source.handle!r} morphs into {pr.target.handle!r} as a faded copy (Manim repeats a "
                "member of the family with fewer, at opacity 0), and the two ends' fill and stroke opacities "
                f"(fill {S[0]} to {T[0]}, stroke {S[1]} to {T[1]}) keep no one ratio, which the morph node's one "
                "opacity cannot fade both by: give the two families the same number of members, or ends whose fill "
                "and stroke opacities are in one proportion")
        if not live:
            return lambda a: 0.0
        S0, T0 = S[live[0]], T[live[0]]
        if sf:  # Manim draws a·T; the bake (1 - a)·S + a·T
            if S0 == 0:
                return None
            if T0 == 0:
                return lambda a: 0.0
            return lambda a: a * T0 / ((1 - a) * S0 + a * T0)
        if T0 == 0:  # the target end faded: Manim draws (1 - a)·S
            return None
        if S0 == 0:
            return lambda a: 0.0
        return lambda a: (1 - a) * S0 / ((1 - a) * S0 + a * T0)

    def _check(self, compiler) -> None:
        """After emission: a writer of an end's node opacity that overlaps the morph is
        refused (the morph reads the source end's opacity at its start and the target
        end's at its end, and what a writer beside it leaves in between is not what
        Manim draws); so is a writer of a faded copy's paint opacity not ordered after the
        morph (the copy's factor is computed from the authored values)."""
        self._check_as(compiler, self)

    def _check_as(self, compiler, item) -> None:
        """`_check` for the timeline's item `item`, which plays these pairs (this
        animation, or one that holds it)."""
        writers, before = compiler.writers, compiler.before
        what, site = type(item).__name__, item.site
        seen: set[int] = set()
        for pr in self._ready():
            for role, end in (("source", pr.source), ("target", pr.target)):
                node = _drawn_node(end)
                if id(node) in seen:
                    continue
                seen.add(id(node))
                for w in writers(node, "opacity"):
                    if w is item or before(w, item) or before(item, w):
                        continue
                    raise NotImplementedError(
                        f"{what} at {site[0]}:{site[1]}: {type(w).__name__} changes its {role}'s opacity "
                        "while it plays; a morph's opacity changing during it is not supported yet. Fade before the "
                        "morph, or fade the result after it")
            for end in (pr.source, pr.target):
                if not end.point:
                    continue
                for prop in ("angle", "rotation"):  # the point stands at the middle of its owner's box
                    for w in writers(end.handle.node, prop):
                        if w is item or before(item, w):
                            continue
                        raise NotImplementedError(
                            f"{what} at {site[0]}:{site[1]}: {type(w).__name__} turns {end.handle!r}, whose members "
                            "Manim grows from (or shrinks to) the middle of its box as it stands, which a turn moves "
                            "off the turned middle of its authored box: give the two families the same members, "
                            "or turn it after the morph")
            if pr.source.faded or pr.target.faded:
                for end in (pr.source, pr.target):
                    node = _drawn_node(end)
                    for prop in ("fill_opacity", "stroke_opacity"):
                        for w in writers(node, prop):
                            if w is item or before(item, w):
                                continue
                            raise NotImplementedError(
                                f"{what} at {site[0]}:{site[1]}: {type(w).__name__} changes the {prop} of "
                                f"{end.handle!r}, which this morph draws a faded copy of (Manim repeats a member of the "
                                "family with fewer), from its authored opacities: change it after the morph, or give "
                                "the two families the same number of members")


# The ends of a morph node before the hand-over names them.
_ANY = CoreGroup(type_name="MorphEnd")


def _drawn_node(end: End):
    """The node whose paint and opacity an end is: the leaf's own (a point's owner's)."""
    return end.handle.node


def _opaque(node) -> bool:
    """Whether `node`'s own opacity is the constant 1 as far as the compile has written:
    its authored base 1 and no clip of it (a fade). A writer beside the morph is refused
    by `_check`."""
    base = node.base("opacity")
    return isinstance(base, (int, float)) and base == 1 and not any(c.prop.name == "opacity" for c in node._clips)


def _read_only(handle, owner) -> None:
    """Marks the drawn handle read only, where the kernel can (V3's `read_only`)."""
    try:
        from palladion.mobject.handle import read_only
    except ImportError:  # V3's marker is not on this base: nothing refuses a write yet
        return
    read_only(handle, owner=owner, why="it draws a morph, which the animation that owns it writes")


__all__ = ["Morphing", "arc_about_out", "child_key"]
