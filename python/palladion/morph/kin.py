"""`TransformFromCopy`, `ClockwiseTransform`, `CounterclockwiseTransform` (C3 AD8), on the form of `morphing.py`.

Ported from `manim/animation/transform.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file).
"""

from __future__ import annotations

import numpy as np

from .family import align
from .morphing import Morphing
from .transform import ReplacementTransform


class TransformFromCopy(Morphing):
    """Morphs a copy of `mobject` into `target_mobject`, which is on screen after it;
    `mobject` stays where it is.

    Manim's is `Transform(target_mobject, mobject)` run backwards: the target, aligned with a copy of the source, is drawn
    from the copy's shape back to its own, at progress `1 - alpha(1 - t)`, along the arc reversed. So here the target
    draws it, from `mobject` as it stands at the start: in its own place in the order where it is on screen already
    (Manim animates it in place), at the top where it is not (Manim's play adds it). `mobject` may be a part drawn
    inside another object (a glyph of an equation)."""

    def __init__(self, mobject, target_mobject, **kwargs):
        super().__init__(mobject, target_mobject, **kwargs)

    def _families(self, tree):
        # Manim aligns the target (its subject) with a copy of the source
        self._aligned = tree(self.target_mobject)
        return [(s, t) for t, s in align(self._aligned, tree(self.mobject), type(self).__name__)]

    def replaces(self):
        return []

    def _comes_on(self) -> list:
        return [self.target_mobject]

    def _keeps_source(self) -> bool:
        return True

    def _suspends_nodes(self) -> list:
        # Manim's `Transform(target, source)` suspends its subject, the target; the source
        # is only copied, and keeps following what it follows while the play runs
        from palladion.mobject.handle import family_nodes

        return family_nodes([self.target_mobject], type(self).__name__) if self.suspend_mobject_updating else []

    def _grouped_mobjects(self) -> list:
        # what a group holding it gathers and suspends (V3's hook): Manim's subject, the target
        return [self.target_mobject]

    def _progress(self, p, index: int, count: int, when=None):
        # Manim's interpolate(1 - alpha), from the target back toward the source's copy:
        # read from the source, that is the pair's progress 1 - alpha(1 - p)
        return 1 - self.alpha(1 - p, index, count)

    def _path_arc(self) -> float:
        return -self._arc  # the same arc, travelled from the other end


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
