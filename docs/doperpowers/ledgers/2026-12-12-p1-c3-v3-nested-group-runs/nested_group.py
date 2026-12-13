"""Pinned Manim CE 0.20.1, 10 fps: Wait(.5), AnimationGroup(AnimationGroup(MoveAlongPath(x, path), group=y)), Wait(.5);
which frames call (on the object itself, not the starting copy the leaf makes) x's and y's updaters, with suspend_mobject_updating varied on the leaf, the inner and the outer group."""
import sys
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 10
VARIANTS = {  # MoveAlongPath's own default is suspend_mobject_updating=False
    "plain": ({}, {}, {}),
    "leaf_on": ({"suspend_mobject_updating": True}, {}, {}),
    "inner_off": ({}, {"suspend_mobject_updating": False}, {}),
    "outer_off": ({}, {}, {"suspend_mobject_updating": False}),
    "inner_outer_off": ({}, {"suspend_mobject_updating": False}, {"suspend_mobject_updating": False}),
}
def frames(calls, pos):
    return sorted({round(t * 10) for t, dt in calls if (dt > 0) == pos})
class S(Scene):
    def construct(self):
        x = Dot(); y = Square(); path = Line(LEFT, RIGHT)
        cx, cy = [], []
        x.add_updater(lambda m, dt: cx.append((round(self.renderer.time, 3), dt)) if m is x else None)
        y.add_updater(lambda m, dt: cy.append((round(self.renderer.time, 3), dt)) if m is y else None)
        self.add(x, y)
        lk, ik, ok = VARIANTS[self.v]
        self.play(Wait(0.5))
        self.play(AnimationGroup(AnimationGroup(MoveAlongPath(x, path, **lk), group=y, **ik), **ok))
        self.play(Wait(0.5))
        print(f"{self.v:16s} x dt>0 {frames(cx, True)} zero {frames(cx, False)} | y dt>0 {frames(cy, True)} zero {frames(cy, False)}")
for v in VARIANTS:
    s = S(); s.v = v; s.render()
