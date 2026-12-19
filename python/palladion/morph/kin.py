"""`TransformFromCopy`, `ClockwiseTransform`, `CounterclockwiseTransform` (C3 AD8; V5
M3), on the morph form of `morphing.py`.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).
"""

from __future__ import annotations

import numpy as np

from .family import align, tree
from .morphing import Morphing
from .transform import ReplacementTransform


class TransformFromCopy(Morphing):
    """Morphs a copy of `mobject` into `target_mobject`, which is on screen after it;
    `mobject` stays where it is.

    Manim's is `Transform(target_mobject, mobject)` run backwards: the target, aligned
    with a copy of the source, is drawn from the copy's shape back to its own, at
    progress `1 - alpha(1 - t)`, along the arc reversed. Here the morph's source is
    `mobject` as it stands at the start and its target `target_mobject` as it stands at
    the end; the drawn node takes the target's paint slot where the target is on screen
    (Manim animates it in place) and comes on at the top where it is not (Manim's play
    adds it), and the target comes on in that slot at the end. `mobject` is never
    replaced, so it may be a part drawn inside another object (a glyph of an equation).
    Differences from Manim: the target is read where it stands at the end, where Manim
    reads it at the start; after the play Manim's target holds the aligned points (the
    same curves, subdivided), here its own."""

    def __init__(self, mobject, target_mobject, **kwargs):
        super().__init__(mobject, target_mobject, **kwargs)

    def _families(self):
        # Manim aligns the target (its subject) with a copy of the source
        what = type(self).__name__
        pairs = align(tree(self.target_mobject, what, self.site), tree(self.mobject, what, self.site), what)
        return [(s, t) for t, s in pairs]

    def _replaced(self):
        return self.target_mobject

    def _suspends_nodes(self) -> list:
        # Manim's `Transform(target, source)` suspends its subject, the target; the source
        # is only copied, and keeps following what it follows while the play runs
        from palladion.mobject.handle import family_nodes

        return family_nodes([self.target_mobject], type(self).__name__) if self.suspend_mobject_updating else []

    def _grouped_mobjects(self) -> list:
        # what a group holding it gathers and suspends (V3's hook): Manim's subject, the target
        return [self.target_mobject]

    def _subject(self, source, target):
        return target  # Manim's subject is the target, aligned with the source's copy

    def _progress(self, p, index: int, count: int):
        # Manim's interpolate(1 - alpha), from the target back toward the source's copy:
        # read from the source, that is the pair's progress 1 - alpha(1 - p)
        return 1 - self.alpha(1 - p, index, count)

    def _progress_bound(self, lo: float, hi: float) -> tuple[float, float]:
        # 1 - r for r in [lo, hi], rounded as the renderer rounds it (monotone)
        return 1.0 - hi, 1.0 - lo

    def _path_arc(self) -> float:
        return -self._arc  # the same arc, travelled from the other end

    def drawn_elsewhere(self) -> list:
        # `ReplacementTransform.drawn_elsewhere`: the target, drawn from the source's place
        return [(self.target_mobject, self.mobject, "play")]


class ClockwiseTransform(ReplacementTransform):
    """`ReplacementTransform` along an arc of half a turn clockwise by default (Manim's
    `ClockwiseTransform`, a `Transform` that leaves the source wearing the target's
    shape: here the target takes its place, as `ReplacementTransform` does)."""

    def __init__(self, mobject, target_mobject, path_arc: float = -np.pi, **kwargs):
        super().__init__(mobject, target_mobject, path_arc=path_arc, **kwargs)


class CounterclockwiseTransform(ReplacementTransform):
    """`ReplacementTransform` along an arc of half a turn counterclockwise by default
    (Manim's `CounterclockwiseTransform`; the handles as `ClockwiseTransform`'s)."""

    def __init__(self, mobject, target_mobject, path_arc: float = np.pi, **kwargs):
        super().__init__(mobject, target_mobject, path_arc=path_arc, **kwargs)


__all__ = ["ClockwiseTransform", "CounterclockwiseTransform", "TransformFromCopy"]
