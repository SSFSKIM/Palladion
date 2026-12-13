"""Pinned Manim CE 0.20.1, 10 fps: Wait(0.5), the play, Wait(0.5), the play on frames 5 to 15; which frames call
d's updater (on d itself). ChangeSpeed rebuilds a held group from its members with only group, run_time, rate_func
and lag_ratio (so the rebuilt group suspends by default), and holds a leaf as it is."""
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 10
def frames(calls, pos):
    return sorted({round(t * 10) for t, dt in calls if (dt > 0) == pos})
def off_group(d):
    return AnimationGroup(Wait(1), group=d, suspend_mobject_updating=False)
CASES = {  # name -> the play
    "outer_introducing_held_off_group": lambda d: AnimationGroup(ChangeSpeed(off_group(d), {0: 1}, introducer=True)),
    "root_held_off_group": lambda d: ChangeSpeed(off_group(d), {0: 1}),
    "root_off_group": lambda d: off_group(d),
    "root_held_on_group": lambda d: ChangeSpeed(AnimationGroup(Wait(1), group=d), {0: 1}),
    "root_held_off_succession": lambda d: ChangeSpeed(Succession(Wait(1), group=d, suspend_mobject_updating=False), {0: 1}),
    "root_held_off_leaf": lambda d: ChangeSpeed(Rotate(d, suspend_mobject_updating=False), {0: 1}),
    "root_held_on_leaf": lambda d: ChangeSpeed(Rotate(d), {0: 1}),
    "outer_introducing_held_off_leaf": lambda d: AnimationGroup(ChangeSpeed(Rotate(d, suspend_mobject_updating=False),
                                                                            {0: 1}, introducer=True)),
    # a held Succession at its defaults (its rebuild suspends as before: a Succession suspends nothing itself)
    "root_held_succession": lambda d: ChangeSpeed(Succession(Wait(1), group=d), {0: 1}),
    "outer_held_succession": lambda d: AnimationGroup(ChangeSpeed(Succession(Wait(1), group=d), {0: 1})),
    "outer_introducing_held_succession": lambda d: AnimationGroup(ChangeSpeed(Succession(Wait(1), group=d), {0: 1},
                                                                              introducer=True)),
}
class S(Scene):
    def construct(self):
        d = Square(); calls = []
        d.add_updater(lambda m, dt: calls.append((round(self.renderer.time, 3), dt)) if m is d else None)
        self.add(d)
        self.play(Wait(0.5))
        self.play(CASES[self.v](d))
        self.play(Wait(0.5))
        print(f"{self.v:33s} d dt>0 {frames(calls, True)} zero {frames(calls, False)}")
for v in CASES:
    ChangeSpeed.is_changing_dt = False
    s = S(); s.v = v; s.render()
