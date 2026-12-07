"""`SpringTo`: a node's translation follows a target with spring dynamics (C3 AD12).

The core's spring clip on translation, a stateful domain baked at build. Its length
is elastic by default: at least one second, stretching to a pinned successor; the
spring keeps the value it reached when its interval ends. It introduces nothing: its
subject is on screen already (`scene.add`, or an animation that introduces it).
"""

from __future__ import annotations

from palladion.mobject.handle import node_of
from palladion.timeline.animation import Animation


class SpringTo(Animation):
    def __init__(self, mobject, target, *, stiffness: float, damping: float, mass: float = 1.0,
                 run_time=(1.0, None), key: str | None = None):
        node_of(mobject, "SpringTo")
        super().__init__(mobject, run_time=run_time, key=key)
        target = tuple(target)
        if len(target) == 2:
            target = (*target, 0.0)
        if len(target) != 3:
            raise ValueError(f"SpringTo: a target is a point of 2 or 3 numbers, got {len(target)}")
        self.target = target
        self.stiffness, self.damping, self.mass = stiffness, damping, mass

    def emit(self, compiler, interval) -> None:
        compiler.spring(self.mobjects[0].node, "translation", target=self.target, during=interval,
                        stiffness=self.stiffness, damping=self.damping, mass=self.mass)
