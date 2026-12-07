"""`SpringTo`: a node's translation follows a target with spring dynamics (C3 AD12).

The core's spring clip on translation, a stateful domain baked at build. Its length
is elastic by default: at least one second, stretching to a pinned successor; the
spring keeps the value it reached when its interval ends. It introduces nothing: its
subject is on screen already (`scene.add`, or an animation that introduces it).

It springs one node's translation, the handle's own (`mobject.node`). A spring of a
collection, or of a handle whose members have nodes of their own, moves every member
by one shared displacement so that the centre arrives at the target (AD2: one
about-point for all); that is not available yet (V5 builds it), and both are refused,
at the author's line and again when the scene is compiled, since a family is live
and may have gained members since.
"""

from __future__ import annotations

from palladion.mobject.handle import family_nodes
from palladion.timeline.animation import Animation


class SpringTo(Animation):
    def __init__(self, mobject, target, *, stiffness: float, damping: float, mass: float = 1.0,
                 run_time=(1.0, None), key: str | None = None):
        _one_node(mobject)
        super().__init__(mobject, run_time=run_time, key=key)
        target = tuple(target)
        if len(target) == 2:
            target = (*target, 0.0)
        if len(target) != 3:
            raise ValueError(f"SpringTo: a target is a point of 2 or 3 numbers, got {len(target)}")
        self.target = target
        self.stiffness, self.damping, self.mass = stiffness, damping, mass

    def emit(self, compiler, interval) -> None:
        _one_node(self.mobjects[0], self.site)  # its family may have changed since
        compiler.spring(self.mobjects[0].node, "translation", target=self.target, during=interval,
                        stiffness=self.stiffness, damping=self.damping, mass=self.mass)


def _one_node(mobject, site=None) -> None:
    nodes = family_nodes([mobject], "SpringTo")
    where = "" if site is None else f" (the SpringTo at {site[0]}:{site[1]})"
    if mobject.node is None:
        raise NotImplementedError(f"SpringTo of a {type(mobject).__name__}{where} is not available yet: it moves the "
                                  "members by one shared displacement so that their centre arrives at the target, "
                                  "which V5 builds")
    if len(nodes) > 1:
        raise NotImplementedError(f"SpringTo of {mobject!r}{where}, whose {len(nodes) - 1} member(s) have nodes of "
                                  "their own, is not available yet: it moves them all by one shared displacement so "
                                  "that their centre arrives at the target, which V5 builds")
