"""Pinned Manim CE 0.20.1, 10 fps: Wait(0.5), AnimationGroup(member), Wait(0.5), the group on frames 5 to 15;
which frames call the tracked object's updater (on the object itself), with the member introducing or not."""
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 10
def frames(calls, pos):
    return sorted({round(t * 10) for t, dt in calls if (dt > 0) == pos})
CASES = {  # name -> member(x, d, path); the tracked object is d
    "blink_introducer": lambda x, d, p: Blink(x, group=d, introducer=True),
    "blink": lambda x, d, p: Blink(x, group=d),
    "changespeed_introducer": lambda x, d, p: ChangeSpeed(Succession(Wait(1), group=d), {0: 1}, introducer=True),
    "changespeed": lambda x, d, p: ChangeSpeed(Succession(Wait(1), group=d), {0: 1}),
    # trunk's other shapes: a plain introducing leaf that does not suspend, a nested group with no group= that introduces
    "leaf_introducer_unsuspending": lambda x, d, p: FadeIn(d, suspend_mobject_updating=False),
    "leaf_unsuspending": lambda x, d, p: Rotate(d, suspend_mobject_updating=False),
    "nested_introducer_unsuspending": lambda x, d, p: AnimationGroup(MoveAlongPath(d, p), introducer=True,
                                                                     suspend_mobject_updating=False),
    "nested_unsuspending": lambda x, d, p: AnimationGroup(MoveAlongPath(d, p), suspend_mobject_updating=False),
}
class S(Scene):
    def construct(self):
        x, d, path = Dot(), Square(), Line(LEFT, RIGHT); calls = []
        d.add_updater(lambda m, dt: calls.append((round(self.renderer.time, 3), dt)) if m is d else None)
        self.add(x, d)
        self.play(Wait(0.5))
        self.play(AnimationGroup(CASES[self.v](x, d, path)))
        self.play(Wait(0.5))
        print(f"{self.v:31s} d dt>0 {frames(calls, True)} zero {frames(calls, False)}")
for v in CASES:
    ChangeSpeed.is_changing_dt = False
    s = S(); s.v = v; s.render()
