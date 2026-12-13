"""Pinned Manim CE 0.20.1, 10 fps: the keywords ChangeSpeed's rebuild of a held group drops (remover, introducer):
Wait(0.5), the play (1 s, frames 5 to 15), Wait(0.5); on which frames x is in the family of the scene list (drawn)."""
from manim import *
config.dry_run = True; config.progress_bar = "none"; config.verbosity = "ERROR"; config.frame_rate = 10
CASES = {
    "group_remover": lambda x: AnimationGroup(Rotate(x), remover=True),
    "held_group_remover": lambda x: ChangeSpeed(AnimationGroup(Rotate(x), remover=True), {0: 1}),
    "succession_introducer": lambda x: Succession(Wait(0.5), Rotate(x, run_time=0.5), introducer=True),
    "held_succession_introducer": lambda x: ChangeSpeed(Succession(Wait(0.5), Rotate(x, run_time=0.5), introducer=True), {0: 1}),
}
class S(Scene):
    def construct(self):
        x = Square(); seen = []
        if "remover" in self.v:
            self.add(x)
        probe = Dot(); probe.add_updater(lambda m, dt: seen.append((round(self.renderer.time * 10), x in self.get_mobject_family_members())))
        self.add(probe)
        self.play(Wait(0.5))
        self.play(CASES[self.v](x))
        self.play(Wait(0.5))
        on = [f for f, there in sorted(set(seen)) if there]
        print(f"{self.v:27s} x listed on frames {on}; probed {sorted({f for f, _ in seen})}")
for v in CASES:
    ChangeSpeed.is_changing_dt = False
    s = S(); s.v = v; s.render()
