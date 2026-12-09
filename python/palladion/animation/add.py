"""Manim's `Add` (C3 V5): puts its subjects on screen and changes nothing.

Ported from `manim/animation/animation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `Add` is an introducer whose begin,
interpolate and finish do nothing, of length 0 unless a run time is given; here it is
a leaf of that length that introduces its subjects at its start (AD5's presence) and
writes no clip. Several subjects are one collection, as Manim's `Group(*mobjects)`.
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.timeline.animation import Animation, _handles_only


class Add(Animation):
    """Puts `mobjects` on screen at once (or at the start of `run_time`, which it then holds)."""

    # Manim's `Add.begin()` is `pass`: it suspends no updater, so what follows an
    # expression keeps following it while an `Add` with a run time plays.
    suspend_mobject_updating = False

    def __init__(self, *mobjects, run_time=0.0, rate_func=smooth, lag_ratio: float = 0.0, key: str | None = None):
        if not mobjects:
            raise TypeError("Add takes at least one mobject")
        _handles_only(mobjects, "Add")
        if len(mobjects) == 1:
            mobject = mobjects[0]
        else:
            from palladion.mobject import Group

            mobject = Group(*mobjects)
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)

    def introduces(self):
        return self.mobjects


__all__ = ["Add"]
