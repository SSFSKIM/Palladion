"""Whether `Wait(frozen_frame=...)` has any effect when the wait is played beside another animation
(pinned Manim CE 0.20.1, dry run, 10 fps). Each line: the case, the frames the play took, and the calls
a time-based updater on a scene mobject received during it."""
from manim import *
import manim

config.dry_run = True
config.frame_rate = 10
out = []


class S(Scene):
    def construct(self):
        calls = []
        d = Dot()
        d.add_updater(lambda m, dt: calls.append(round(float(dt), 3)))
        self.add(d)
        x = Square()

        def case(name, *anims):
            calls.clear()
            n0 = self.renderer.num_plays
            t0 = self.renderer.time
            self.play(*anims)
            out.append((name, "time", round(self.renderer.time - t0, 3), "calls", len(calls), list(calls)))

        case("lone Wait(0.5)", Wait(0.5))
        case("lone Wait(0.5, frozen_frame=True)", Wait(0.5, frozen_frame=True))
        case("lone Wait(0.5, frozen_frame=False)", Wait(0.5, frozen_frame=False))
        case("Wait(0.5) beside FadeIn(0.3)", Wait(0.5), FadeIn(x, run_time=0.3))
        case("Wait(0.5, frozen_frame=True) beside FadeIn(0.3)", Wait(0.5, frozen_frame=True), FadeIn(x, run_time=0.3))
        case("Wait(0.5, frozen_frame=False) beside FadeIn(0.3)", Wait(0.5, frozen_frame=False), FadeIn(x, run_time=0.3))


S().render()
print("manim", manim.__version__)
for o in out:
    print(*o)
