"""`FadeTransform` and `FadeTransformPieces` (C3 V5 M3).

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim plays the source and a copy of the target at once (`Group(source,
target.copy())`): the source moves onto the target's box (`replace(target,
stretch=True)`, or a uniform scale to its `dim_to_match` where `stretch=False`) while it
fades to nothing, and the copy moves from the source's box onto its own while it fades
in (`ghost_to`, `set_opacity(0)`). The play puts the two on top, the copy above; at the
end the group is taken off, the source restored as it was built, and the target itself,
never animated, is put on screen at the top. `FadeTransformPieces` aligns the two
objects' members first (`align_submobjects`) and ghosts each member of one family onto
the member at the same place in the other, each by its own box. A `lag_ratio` staggers
the members with points of the group, the source's then the copy's, as one family.

No points are morphed, so nothing is baked: the copy of the target is made at the
hand-over (its nodes keyed `<key>.target.<i>`, i over its members with points), each
moving handle is recorded on the kernel's view of it (`mob.animate.replace(...)`,
`animation/recorded.py`), the source's forward and the copy's backward, and each fades
by its node's opacity, which multiplies its paint as Manim's interpolated alpha does.
Under a lag each member with points moves and fades at its own index in the group's
family: the view staggers a family's members about the family's map, offset here to
the group's index (the copy's members after the source's). A piece's end state depends
only on its own box and the box it is ghosted onto, whatever its owners were ghosted
onto before it, so the pieces are recorded leaf by leaf.

Refused: an arc (`path_arc`; Manim moves the points of a stretch along arcs, which no
transform of the node holds: the warp form, `ApplyMatrix`, is the way); under a lag, a
member with points and members of its own (its fade would carry them) and a family the
view cannot stagger (a node that carries its members); for the pieces, a member that has
points of its own and members too, and two families whose shapes do not zip (Manim
raises `ValueError` there); and, at the author's line, a source or target whose box Python
cannot read (a surface's, which the build makes; a laid-out one's where the measure does
not answer the layout), naming a fade of each by a shift given as numbers. Differences
from Manim: the copy is made of the target as authored, where Manim copies it as it
stands when the animation is built, so a target
moved by an animation before this one is refused; and the copy and then the target take the
source's place in the order (`_takes_place_of`), where Manim's play and its clean-up bring
them to the top. A target drawn inside an owner off screen until then comes on with its
owner, as its frame. Open (V3's
question, who holds a target after a clean-up): a target drawn inside an owner already
on screen stays in its owner's place, where Manim's `scene.add` takes it out of the owner
and draws it above everything (`test_transform_fade.py`, a strict xfail).
"""

from __future__ import annotations

from dataclasses import dataclass, field
from dataclasses import replace as _with

from palladion.animation._base import ManimAnimation
from palladion.animation.fading import unwrapped
from palladion.expr import Expr
from palladion.mobject.lag import is_typeset, lag_units
from palladion.timeline.animation import Change, _handles_only

from .morphing import child_key


def _as_it_was(cur):
    return cur


@dataclass
class _Ghost:
    """A moving handle: the handle whose box it is ghosted onto, whether it is the
    source's (forward) or the copy's, the nodes its fade writes, and the Manim index of
    its first member with points in the group's family."""

    handle: object
    onto: object
    forward: bool
    fading: list = field(default_factory=list)
    index: int = 0
    chain: object = None
    own: bool = False  # only its own node moves: its members are ghosted by their own (the pieces')


class FadeTransform(ManimAnimation):
    """Fades `mobject` out as it moves onto `target_mobject`'s place, and a copy of the
    target in as it comes from the source's (the module's docstring)."""

    def __init__(self, mobject, target_mobject, stretch: bool = True, dim_to_match: int = 1, **kwargs):
        what = type(self).__name__
        _handles_only((target_mobject,), what)
        for k in ("path_func", "path_arc_centers"):
            if kwargs.pop(k, None) is not None:
                raise NotImplementedError(f"{what}: {k} moves the points along a path of Python's; give no path")
        arc = unwrapped(kwargs.pop("path_arc", 0))
        kwargs.pop("path_arc_axis", None)
        if isinstance(arc, Expr) or arc != 0:  # an expression is refused as such, not by its `!=`
            raise NotImplementedError(f"{what}: path_arc moves the points of a stretch along arcs, which no "
                                      "transform of a node holds; fade along straight paths, or write the arc as "
                                      "a warp (ApplyMatrix, ApplyPointwiseFunction)")
        if kwargs.get("remover") or kwargs.get("introducer"):
            raise TypeError(f"{what}: remover and introducer are fixed by the class (it introduces its target "
                            "and removes its source)")
        super().__init__(mobject, **kwargs)
        self.target_mobject = target_mobject
        self.stretch, self.dim_to_match = stretch, dim_to_match
        self._copy = None

    # -- the hand-over ---------------------------------------------------------------
    def _make_copy(self):
        """The copy of the target the play animates (Manim's `target_mobject.copy()`),
        its members with points keyed `<key>.target.<i>`."""
        self._copy = self.target_mobject.copy()
        for i, m in enumerate(self._copy.family_members_with_points()):
            m.node.key = child_key(self.key, f"target.{i}")
        return self._copy

    def _ghosts(self) -> list[_Ghost]:
        source, copy = self.mobject, self._make_copy()
        n = len(self._units(source))
        return [_Ghost(source, self.target_mobject, True, index=0),
                _Ghost(copy, source, False, index=n)]

    def _members_needed(self) -> list:
        return [m for m in (self.mobject, self.target_mobject) if is_typeset(m)] if self.lag_ratio else []

    def _units(self, handle) -> list:
        """The members of a moving handle a lag starts one after another (`mobject.lag`)."""
        return lag_units(handle) if self.lag_ratio else handle.family_members_with_points()

    def _count(self, ghosts) -> int:
        """How many members the lag goes over, the two sides' together, as Manim counts them."""
        return sum(len(self._units(g.handle)) for g in ghosts)

    def _set_up(self):
        ghosts = self._ghosts()
        count = self._count(ghosts)
        for g in ghosts:
            members = self._units(g.handle)
            if self.lag_ratio:
                g.chain = g.handle.animate(lag_ratio=self.lag_ratio)
            else:
                g.chain = g.handle.animate()
            g.chain.site = self.site
            self._fit(g)
            if not self.lag_ratio:
                g.fading = [(n, g.index) for n in family_nodes_outermost(g.handle)]
                continue
            order = g.chain.__dict__.get("_order", members)
            if len(members) > 1 and [id(m) for m in order] != [id(m) for m in members]:
                raise NotImplementedError(
                    f"{type(self).__name__}: a lag_ratio staggers the members of {g.handle!r} in Manim's order, and "
                    "the view staggers its drawn parts, which differ (a node that carries its members): fade them "
                    "without a lag")
            for m in members:
                if not is_typeset(m) and any(k is not m for k in m.family_members_with_points()):
                    raise NotImplementedError(
                        f"{type(self).__name__}: under a lag_ratio {m!r} has points of its own and members with "
                        "points, which Manim fades each at its own progress and its node's opacity would carry as "
                        "one: fade without a lag, or give it no points of its own")
            g.fading = [(m.node, g.index + i) for i, m in enumerate(members)]
        return ghosts, count

    def _fit(self, g: _Ghost) -> None:
        """Records `g`'s handle moving onto its partner's box (Manim's `replace`). Where that
        read fails for a box the build makes, refused at the author's line, naming a fade by
        a shift given as numbers: a surface's, or a laid-out one's the run's measure does
        not answer (another failure, the layout's own reason, is raised as it is)."""
        try:
            g.chain.replace(g.onto, dim_to_match=self.dim_to_match, stretch=self.stretch)
        except TypeError as e:
            raise self._unread(g, e) from e

    def _unread(self, g: _Ghost, e: TypeError) -> Exception:
        """The refusal for `e`, raised reading `g`'s boxes, by where it was raised; `e`
        itself where it is not a box the build makes."""
        from palladion.animation._warp import NO_GEOMETRY
        from palladion.ir.diagnostics import DiagnosticError
        from palladion.layout import measure
        from palladion.mobject.handle import Mobject

        tb = e.__traceback__
        while tb.tb_next is not None:
            tb = tb.tb_next
        code, what = tb.tb_frame.f_code, type(self).__name__
        form = ("fade out the source and in the target by a shift given as numbers instead: "
                "AnimationGroup(FadeOut(source, shift=v), FadeIn(target, shift=v)), v the vector from the source's "
                "place to the target's")
        failed = tb.tb_frame.f_locals  # the read that failed names what it read
        if code is Mobject._point_groups.__code__:  # a node whose extent is the build's (a surface)
            built = failed.get("self")
            name = f"{built!r} is a {built.node.type_name} node" if built is not None else "a subject is a node"
            why = f"{name}, whose geometry and box the build makes"
        elif code is measure._ask.__code__:  # the provider does not answer the layout of `root`
            laid = failed.get("root")
            name = "the subject" if laid is None else repr(laid)
            why = (f"{name} has its box where a layout puts it, which the build solves and this run's measure does "
                   "not answer")
        else:  # another reason (the layout's own, with its form): as it was raised
            return e
        return DiagnosticError(NO_GEOMETRY, f"{what}: {why}, so the fade cannot fit one box onto the other; {form}.",
                               *self.site)

    # -- presence (AD5) --------------------------------------------------------------
    def _copies(self) -> list:
        """The copies of the target this hand-over made, which the play brings on and
        takes off."""
        self._ready()
        return [self._copy]

    def introduces(self):
        return self._copies()

    def _takes_place_of(self):
        """Whose place what this brings on takes: the source keeps it, and the copy and then the target lie
        directly over it. (On the "manim" clock `places` and `places_at_end` bring both to the top.)"""
        return self.mobject

    def places(self):
        # Manim's play adds the group of the two at the top: the source above what it was
        # below, the copy above the source
        return ((self.mobject, "front"), *((c, "front") for c in self._copies()))

    def introduces_at_end(self):
        return [(self.target_mobject, None)]  # Manim's clean-up: `scene.add(target)`, the original

    def places_at_end(self):
        # the clean-up's `scene.add(target)` re-adds a target already on screen at the top
        # (the kernel's `places_at_end`; one that lacks it leaves the target in its place)
        return [(self.target_mobject, "front")]

    def removes(self):
        return (self.mobject, *self._copies())

    def _handles(self) -> list:
        return [self.mobject, self.target_mobject, *([self._copy] if self._copy is not None else [])]

    def _copy_tree(self, made: dict):
        new = super()._copy_tree(made)
        new._copy = None
        return new

    # -- change (AD7) ----------------------------------------------------------------
    def changes(self) -> list[Change]:
        ghosts, count = self._ready()
        out = []
        for g in ghosts:
            def shape(t, forward=g.forward):  # the edit's progress at the rate function's argument t
                r = self.rate_func(1 - t if self.reverse_rate_function else t)
                return r if forward else 1.0 - r

            chain = g.chain
            if self.lag_ratio:  # each member at its index in the group's family
                def alpha(p, i, n, g=g):
                    a = self.alpha(p, g.index + i, count)
                    return a if g.forward else 1.0 - a

                chain.alpha = alpha
            chain.rate_func = shape
            moved = chain.changes()
            if g.own:
                moved = [c for c in moved if c.node is g.handle.node]
            for n, k in g.fading:
                if g.forward:  # fades out, and is restored at the end (Manim's `restore`, off screen)
                    moved.append(Change(n, "opacity", lambda p, cur, k=k: (cur[0] * (1.0 - self.alpha(p, k, count)),)))
                else:
                    base = n.base("opacity")
                    moved.append(Change(n, "opacity", lambda p, cur, base=base, k=k:
                                        (base * self.alpha(p, k, count),)))
            if g.forward:
                moved = [_with(c, tween=None, finish=_as_it_was) for c in moved]
            elif self.lag_ratio:
                moved = [_with(c, tween=None) for c in moved]
            out.extend(moved)
        return out

    def _check(self, compiler) -> None:
        """The copy is the target as authored: a writer of the target that the tree does
        not prove to start after this animation is refused unless the target holds its
        authored value when this one starts (Manim copies the target as it stands when the
        animation is built)."""
        self._check_as(compiler, self)

    def _check_as(self, compiler, item) -> None:
        """`_check` for the timeline's item `item` that plays this one (itself, or a
        `TransformMatchingShapes` that holds it)."""
        if _delayed(compiler, item):
            raise NotImplementedError(
                f"{type(item).__name__} at {item.site[0]}:{item.site[1]} begins after its lagged group does, and "
                "Manim's group begins every member at its own start: until its window opens it shows the copy of "
                "the target where the target stands, at its own opacity (the state before ghosting), which the "
                "group's one clip cannot hold before the window. Put it first in the group (no delay), or play it "
                "after the group in a Sequential")
        check_copied(compiler, item, [self.target_mobject])


def check_copied(compiler, item, targets) -> None:
    """Refuses a writer of `targets` (or of the owners they are drawn inside) that the
    tree does not prove to start after `item`, unless the timeline holds the authored value
    when `item` starts: `item` plays a copy of them made as authored (Manim copies them as
    they stand when the animation is built)."""
    from palladion.mobject.handle import family_nodes
    from palladion.mobject.membership import _is_root

    writers, before = compiler.writers, compiler.before
    nodes = family_nodes(list(targets), type(item).__name__)
    ids = {id(n) for n in nodes}
    owners, seen = [], set(ids)
    for n in nodes:  # the owners the target is drawn inside: their transform places it too
        p = n.parent
        while p is not None and not _is_root(p) and id(p) not in seen:
            seen.add(id(p))
            owners.append(p)
            p = p.parent
    for n, props in [*((n, _MOVED) for n in nodes), *((p, _PLACED) for p in owners)]:
        for prop in props:
            for w in writers(n, prop):
                if w is item or before(item, w):
                    continue
                held = None if prop == "geometry" else compiler.held(n, prop, at=item)
                if held is not None and _same(held, n.base(prop)):
                    continue
                whose = "the target" if id(n) in ids else "an owner the target is drawn inside"
                if not before(w, item):
                    raise NotImplementedError(
                        f"{type(item).__name__} at {item.site[0]}:{item.site[1]}: {type(w).__name__} changes {prop} of "
                        f"{whose} while it plays, and the play fades in a copy of the target as authored: "
                        f"{compiler.put_in_order(item, w)}")
                raise NotImplementedError(
                    f"{type(item).__name__} at {item.site[0]}:{item.site[1]}: {type(w).__name__} changes "
                    f"{prop} of {whose} before it, and the play fades in a copy of the target as authored: "
                    "write the change into the target before the timeline, or apply it after the fade")


def _delayed(compiler, item) -> bool:
    """Whether `item` starts after the lagged group that begins it (a nonzero start in a
    group that is not a Succession, at any depth of groups that begin together)."""
    from palladion.timeline.composition import AnimationGroup, Succession

    x = item
    while True:
        place = compiler.places.get(id(x))
        g = None if place is None else place.parent
        if not isinstance(g, AnimationGroup) or isinstance(g, Succession):
            return False
        if g.timings[place.index][0] > 0:
            return True
        x = g


def _same(held, base) -> bool:
    """Whether the components `held` are the authored `base` (numbers)."""
    base = list(base) if isinstance(base, (tuple, list)) or hasattr(base, "tolist") else [base]
    return len(base) == len(held) and all(isinstance(b, (int, float)) or hasattr(b, "item") for b in base) \
        and all(float(a) == float(b) for a, b in zip(held, base, strict=True))


_PLACED = ("translation", "angle", "rotation", "scale")
_MOVED = ("translation", "angle", "rotation", "scale", "geometry", "opacity", "fill_color", "fill_opacity",
          "stroke_color", "stroke_opacity", "stroke_width")


class FadeTransformPieces(FadeTransform):
    """`FadeTransform` member by member: the source's family aligned with the copy's
    (Manim's `align_submobjects`), each member of one ghosted onto the member at its place
    in the other (the module's docstring)."""

    def _ghosts(self) -> list[_Ghost]:
        from palladion.tex.matching import _distribute

        what = type(self).__name__
        copy = self._make_copy()
        a, b = list(self.mobject.submobjects), list(copy.submobjects)
        if bool(a) != bool(b):
            raise NotImplementedError(f"{what}: {self.mobject if not a else self.target_mobject!r} has no members, "
                                      "which Manim gives points to ghost the other's onto: use FadeTransform")
        # Manim ghosts each member of the source's family, its root first, onto the member at
        # its place in the target's (`zip(source.get_family(), target.get_family())`)
        fa = [(self.mobject, False), *_family(_distribute([(m, False) for m in a], max(0, len(b) - len(a))))]
        fb = [(copy, False), *_family(_distribute([(m, False) for m in b], max(0, len(a) - len(b))))]
        if len(fa) != len(fb):
            raise ValueError(f"{what}: the two families have {len(fa)} and {len(fb)} members once aligned, which "
                             "Manim zips strictly (it raises here too): give the pieces the same structure, or use "
                             "FadeTransform")
        index = {}  # each side's members with points, faded copies included, in Manim's order
        for side, fam in ((0, fa), (1, fb)):
            with_points = [k for k, (h, _) in enumerate(fam) if _draws(h)]
            base = 0 if side == 0 else sum(1 for h, _ in fa if _draws(h))
            for j, k in enumerate(with_points):
                index[(side, k)] = base + j
        self._pieces_count = sum(1 for h, _ in (*fa, *fb) if _draws(h))
        out = []
        for k, ((ha, ga), (hb, gb)) in enumerate(zip(fa, fb, strict=True)):
            for side, h, faded, onto, forward in ((0, ha, ga, hb, True), (1, hb, gb, ha, False)):
                if faded or not _draws(h):  # a faded copy draws nothing; a group has no points
                    continue
                # a member with points and members: its own points move with its family's box onto
                # its partner's (Manim's replace of the family), its members then by their own
                out.append(_Ghost(h, onto, forward, index=index[(side, k)], own=bool(h.submobjects)))
        return out

    def _count(self, ghosts) -> int:
        return self._pieces_count

    def _set_up(self):
        ghosts = self._ghosts()
        for g in ghosts:
            g.chain = g.handle.animate()
            g.chain.site = self.site
            self._fit(g)
            g.fading = [(g.handle.node, g.index)]
        return ghosts, self._count(ghosts)


def _draws(h) -> bool:
    """Whether `h` has points its own node draws (a rigid owner's or a layout container's
    points are its members', which its node only carries: they are ghosted as the members)."""
    from palladion.core import Group as CoreGroup

    return bool(h._has_own_points()) and not isinstance(h.node, CoreGroup) and not getattr(h, "LAYS_OUT", False)


def _family(members: list[tuple]) -> list[tuple]:
    """The families of `(member, faded)` in turn, pre-order, each member with whether it is
    (in) a faded copy."""
    out = []
    for m, faded in members:
        stack = [m]
        while stack:
            x = stack.pop()
            out.append((x, faded))
            stack.extend(reversed(list(x.submobjects)))
    return out


def family_nodes_outermost(h) -> list:
    """The nodes a fade of `h` writes: those of its family no other of them holds."""
    from palladion.mobject.handle import family_nodes

    nodes = family_nodes([h], "FadeTransform")
    ids = {id(n) for n in nodes}
    out = []
    for n in nodes:
        p = n.parent
        while p is not None and id(p) not in ids:
            p = p.parent
        if p is None:
            out.append(n)
    return out


__all__ = ["FadeTransform", "FadeTransformPieces"]
