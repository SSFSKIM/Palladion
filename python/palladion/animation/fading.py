"""`FadeIn` (C3 AD12, for the fixture; V5 owns the animation vocabulary and builds
Manim's full `FadeIn` on this).

Puts its subjects on screen at its start and tweens each one's opacity from 0 to its
base opacity under the rate function (Manim's default, `smooth`): each outermost
one's, since a node's opacity multiplies its subtree's.
"""

from __future__ import annotations

from palladion.mobject.handle import Mobject
from palladion.rate import smooth
from palladion.timeline.animation import Animation, Change


class FadeIn(Animation):
    def __init__(self, *mobjects: Mobject, run_time=1.0, rate_func=smooth, key: str | None = None):
        if not mobjects:
            raise TypeError("FadeIn takes at least one mobject")
        super().__init__(*mobjects, run_time=run_time, rate_func=rate_func, key=key)

    def introduces(self):
        return self.mobjects

    def changes(self) -> list[Change]:
        out = []
        for n in self.outermost_subjects():  # opacity multiplies down the tree: once per subtree
            base = n.base("opacity")
            out.append(Change(n, "opacity", lambda p, cur, base=base: (base * self.alpha(p),),
                              tween=(0.0, base, self.rate_func)))
        return out
