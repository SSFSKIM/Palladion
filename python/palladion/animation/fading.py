"""`FadeIn` (C3 AD12, for the fixture; V5 owns the animation vocabulary and builds
Manim's full `FadeIn` on this).

Puts its subjects on screen at its start and tweens each one's opacity from 0 to its
base opacity under the rate function (Manim's default, `smooth`).
"""

from __future__ import annotations

from palladion.core import Node
from palladion.core.properties import UNSET
from palladion.ir import schema_fb as fb
from palladion.rate import smooth
from palladion.timeline.animation import Animation


class FadeIn(Animation):
    def __init__(self, *mobjects: Node, run_time=1.0, rate_func=smooth, key: str | None = None):
        if not mobjects:
            raise TypeError("FadeIn takes at least one mobject")
        for m in mobjects:
            if not isinstance(m, Node):
                raise TypeError(f"FadeIn: {type(m).__name__} is not a mobject")
        super().__init__(*mobjects, run_time=run_time, rate_func=rate_func, key=key)

    def introduces(self):
        return self.mobjects

    def emit(self, compiler, interval) -> None:
        for m in self.mobjects:
            base = m._props.get(fb.PropertyId.Opacity, UNSET[fb.PropertyId.Opacity])
            compiler.tween(m, "opacity", start=0.0, to=base, during=interval, rate=self.rate_func)
