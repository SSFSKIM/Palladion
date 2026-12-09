"""`FadeTransform` and `FadeTransformPieces` (C3 V5 M3).

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).

Manim plays both objects at once: the source moves onto the target's box
(`replace(target, stretch=True)`, or a uniform scale to its `dim_to_match` where
`stretch=False`) while it fades to nothing, and a copy of the target moves from the
source's box onto its own while it fades in (`ghost_to`, `set_opacity(0)`). The play
puts both on top, the target above; at the end the source is taken off and restored as
it was built, and the target is put on screen. `FadeTransformPieces` aligns the two
objects' members first (`align_submobjects`) and ghosts each member of one family onto
the member at the same place in the other, each by its own box.

No points are morphed, so nothing is baked: each moving member is recorded on the
kernel's view of it (`mob.animate.replace(...)`, `animation/recorded.py`), the source's
forward and the target's backward, and each fades by its node's opacity, which
multiplies its paint as Manim's interpolated alpha does. A member's end state depends
only on its own box and the box it is ghosted onto, whatever its owners were ghosted
onto before it, so the pieces are recorded leaf by leaf.

Refused: an arc (`path_arc`; Manim moves the points of a stretch along arcs, which no
transform of the node holds: the warp form, `ApplyMatrix`, is the way); a `lag_ratio`
(Manim staggers the pieces of both objects as one family, which the views' lag does not
count); for the pieces, a member that has points of its own and members too, and two
families whose shapes do not zip (Manim raises `ValueError` there).
"""

from __future__ import annotations

from dataclasses import replace as _with

from palladion.animation._base import ManimAnimation
from palladion.timeline.animation import Change, _handles_only


def _as_it_was(cur):
    return cur


class FadeTransform(ManimAnimation):
    """Fades `mobject` out as it moves onto `target_mobject`'s place, and the target in
    as it comes from the source's (the module's docstring)."""

    def __init__(self, mobject, target_mobject, stretch: bool = True, dim_to_match: int = 1, **kwargs):
        what = type(self).__name__
        _handles_only((target_mobject,), what)
        for k in ("path_func", "path_arc_centers"):
            if kwargs.pop(k, None) is not None:
                raise NotImplementedError(f"{what}: {k} moves the points along a path of Python's; give no path")
        arc = kwargs.pop("path_arc", 0)
        kwargs.pop("path_arc_axis", None)
        if arc != 0:
            raise NotImplementedError(f"{what}: path_arc moves the points of a stretch along arcs, which no "
                                      "transform of a node holds; fade along straight paths, or write the arc as "
                                      "a warp (ApplyMatrix, ApplyPointwiseFunction)")
        if kwargs.get("lag_ratio", 0):
            raise NotImplementedError(f"{what}: a lag_ratio staggers the members of the source and of the target "
                                      "as one family, which is not available; fade them without a lag, or stagger "
                                      "FadeIn and FadeOut of the members in a LaggedStart")
        if kwargs.get("remover") or kwargs.get("introducer"):
            raise TypeError(f"{what}: remover and introducer are fixed by the class (it introduces its target "
                            "and removes its source)")
        super().__init__(mobject, **kwargs)
        self.target_mobject = target_mobject
        self.stretch, self.dim_to_match = stretch, dim_to_match

    # -- the hand-over ---------------------------------------------------------------
    def _ghosts(self) -> list[tuple]:
        """(moving handle, the handle whose box it is ghosted onto, from the source?)."""
        return [(self.mobject, self.target_mobject, True), (self.target_mobject, self.mobject, False)]

    def _set_up(self):
        chains = []
        for h, onto, forward in self._ghosts():
            chain = h.animate()
            chain.site = self.site
            chain.replace(onto, dim_to_match=self.dim_to_match, stretch=self.stretch)
            fading = family_nodes_outermost(h) if h is self.mobject or h is self.target_mobject else [h.node]
            chains.append((chain, forward, fading))
        return chains

    # -- presence (AD5) --------------------------------------------------------------
    def introduces(self):
        return (self.target_mobject,)

    def places(self):
        # Manim's play adds the group of the two at the top: the source above what it was
        # below, the target above the source
        return ((self.mobject, "front"), (self.target_mobject, "front"))

    def removes(self):
        return (self.mobject,)

    def _handles(self) -> list:
        return [self.mobject, self.target_mobject]

    # -- change (AD7) ----------------------------------------------------------------
    def changes(self) -> list[Change]:
        out = []
        for chain, forward, fading in self._ready():
            def shape(t, forward=forward):
                r = self.rate_func(1 - t if self.reverse_rate_function else t)
                return r if forward else 1.0 - r

            chain.rate_func = shape
            moved = chain.changes()
            for n in fading:
                if forward:  # fades out, and is restored at the end (Manim's `restore`, off screen)
                    moved.append(Change(n, "opacity", lambda p, cur: (cur[0] * (1.0 - self.alpha(p)),)))
                else:
                    base = n.base("opacity")
                    moved.append(Change(n, "opacity", lambda p, cur, base=base: (base * self.alpha(p),)))
            if forward:
                moved = [_with(c, tween=None, finish=_as_it_was) for c in moved]
            out.extend(moved)
        return out


class FadeTransformPieces(FadeTransform):
    """`FadeTransform` member by member: the two families aligned (Manim's
    `align_submobjects`), each member of one ghosted onto the member at its place in the
    other (the module's docstring)."""

    def _ghosts(self) -> list[tuple]:
        from palladion.tex.matching import _distribute

        what = type(self).__name__
        a, b = list(self.mobject.submobjects), list(self.target_mobject.submobjects)
        if not a or not b:
            raise NotImplementedError(f"{what}: {self.mobject if not a else self.target_mobject!r} has no members, "
                                      "which Manim gives points to ghost the other's onto: use FadeTransform")
        fa = _family(_distribute([(m, False) for m in a], max(0, len(b) - len(a))))
        fb = _family(_distribute([(m, False) for m in b], max(0, len(a) - len(b))))
        if len(fa) != len(fb):
            raise ValueError(f"{what}: the two families have {len(fa)} and {len(fb)} members once aligned, which "
                             "Manim zips strictly (it raises here too): give the pieces the same structure, or use "
                             "FadeTransform")
        out = []
        for (ha, ga), (hb, gb) in zip(fa, fb, strict=True):
            for h, faded, onto, forward in ((ha, ga, hb, True), (hb, gb, ha, False)):
                if faded or not h._has_own_points():  # a faded copy draws nothing; a group has no points
                    continue
                if h.submobjects:
                    raise NotImplementedError(f"{what}: {h!r} has points of its own and members, which Manim ghosts "
                                              "one after the other; ghost its members, or use FadeTransform")
                out.append((h, onto, forward))
        return out

    def _set_up(self):
        chains = []
        for h, onto, forward in self._ghosts():
            chain = h.animate()
            chain.site = self.site
            chain.replace(onto, dim_to_match=self.dim_to_match, stretch=self.stretch)
            chains.append((chain, forward, [h.node]))
        return chains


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
