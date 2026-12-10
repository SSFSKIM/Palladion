"""The morph pilot's `ReplacementTransform` as it stood before V5 M3 (78ae6e1a's
`palladion/morph/transform.py`, single opaque paths only), kept as the oracle of the
form a scene that never reads `t.morph` must still build, byte for byte
(`test_transform_follow.py`). Not a public class; nothing imports it but that test.

One change from the pilot, the kernel's (V3's `Compiler.clock`): the progress is a tween
of `morph_progress` on the animation's clock, where the pilot wrote a change of progress
(the clip the engine has the longest, the same values: 0 + 1·alpha)."""

from __future__ import annotations

from palladion.animation._base import ManimAnimation
from palladion.core import Morph
from palladion.mobject.handle import Mobject


class PilotReplacementTransform(ManimAnimation):
    def __init__(self, mobject, target_mobject, *, key: str | None = None, **kwargs):
        super().__init__(mobject, key=key, **kwargs)
        self.target_mobject = target_mobject
        self.morph = None

    def _prepare(self) -> None:
        source, target = self.mobject.node, self.target_mobject.node
        if self.morph is None:
            self.morph = Mobject(Morph(source, target, during=None, path_arc=0.0))
        node = self.morph.node
        node.source, node.target = source, target
        node.key = node.key or (None if self.key is None else f"{self.key}.morph")
        for attr in ("fill_rule", "join", "cap", "miter_limit"):
            if hasattr(source, attr):
                setattr(node, attr, getattr(source, attr))
        node.z_index = source.base("z_index")

    def _handles(self) -> list:
        return [*self.mobjects, self.target_mobject, *([self.morph] if self.morph is not None else [])]

    def replaces(self):
        return [(self.morph, self.mobject)]

    def introduces(self):
        return ()

    def introduces_at_end(self):
        return [(self.target_mobject, self.morph)]

    def removes(self):
        return [self.morph]

    def emit(self, compiler, interval) -> None:
        from palladion import expr as X

        clock = compiler.clock(self)
        self.morph.node.during = clock.interval
        compiler.tween(self.morph.node, "morph_progress", start=0.0, to=1.0, during=clock,
                       rate=lambda p: X.lift(self.alpha(p)))
