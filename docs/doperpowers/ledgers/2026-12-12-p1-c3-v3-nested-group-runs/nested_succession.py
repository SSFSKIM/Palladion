"""Pinned Manim CE 0.20.1, 10 fps: Wait(.5), AnimationGroup(Succession(Wait(1), group=d)), Wait(.5), with
suspend_mobject_updating varied on the Succession and the outer group; which frames call d's updater (on d itself)."""
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 10
VARIANTS = {"plain": ({}, {}), "inner_off": ({"suspend_mobject_updating": False}, {}),
            "outer_off": ({}, {"suspend_mobject_updating": False}),
            "both_off": ({"suspend_mobject_updating": False}, {"suspend_mobject_updating": False})}
def frames(calls, pos):
    return sorted({round(t * 10) for t, dt in calls if (dt > 0) == pos})
class S(Scene):
    def construct(self):
        d = Square(); calls = []
        d.add_updater(lambda m, dt: calls.append((round(self.renderer.time, 3), dt)) if m is d else None)
        self.add(d)
        ik, ok = VARIANTS[self.v]
        self.play(Wait(0.5))
        self.play(AnimationGroup(Succession(Wait(1), group=d, **ik), **ok))
        self.play(Wait(0.5))
        print(f"{self.v:10s} d dt>0 {frames(calls, True)} zero {frames(calls, False)}")
for v in VARIANTS:
    s = S(); s.v = v; s.render()
