"""Manim's creation animations (C3 V5): `Create`.

Ported from `manim/animation/creation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim replaces each drawn member's points, every
frame, by the part of them between two proportions of its curves
(`pointwise_become_partial`); here that part is the member's visible range (the engine's
trim, AD8), a function of progress, asked of the member (`reveal.py`).
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.timeline.animation import Animation, Change

from .reveal import reveal


class ShowPartial(Animation):
    """The base of the reveals: of each drawn member (the subject's family members with
    points, in Manim's order) the part `_bounds(a)` shows at the member's own progress
    `a`, which is the animation's under its rate function and lag (`alpha`).

    The members are asked at the hand-over (`_prepare`), where an equation declares its
    glyphs: a reveal of an equation is always per glyph, each with its own range under
    the lag, as Manim's is."""

    def _bounds(self, a) -> tuple:
        """`(start, end)` proportions at member progress `a`; None for an end that stays."""
        raise NotImplementedError

    def _prepare(self) -> None:
        members = self.mobjects[0].family_members_with_points()
        n = len(members)
        lo, hi = self._bounds(0.0)
        self._revealed = []
        for i, m in enumerate(members):
            self._revealed.extend(reveal(
                m, None if lo is None else (lambda p, i=i: self._bounds(self.alpha(p, i, n))[0]),
                None if hi is None else (lambda p, i=i: self._bounds(self.alpha(p, i, n))[1])))

    def changes(self) -> list[Change]:
        if "_revealed" not in self.__dict__:  # a kernel that does not ask `_prepare` yet
            self._prepare()
            return self.__dict__.pop("_revealed")
        return list(self._revealed)


class Create(ShowPartial):
    """Draws `mobject` from the start of each of its paths to the end, one member after
    another (`lag_ratio` 1), and puts it on screen."""

    def __init__(self, mobject, lag_ratio: float = 1.0, introducer: bool = True, *, run_time=1.0, rate_func=smooth,
                 key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.introducer = introducer

    def introduces(self):
        return self.mobjects if self.introducer else ()

    def _bounds(self, a) -> tuple:
        return (None, a)


__all__ = ["ShowPartial", "Create"]
