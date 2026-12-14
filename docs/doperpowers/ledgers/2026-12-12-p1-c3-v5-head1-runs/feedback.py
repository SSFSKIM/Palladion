"""Manim CE: feedback across one object's updaters, each stateless alone, drawn by the pinned
release; per drawn frame, the scene time, the calls so far and d's fill and stroke opacity.

The scene (d = Dot() with stroke opacity 1, not added before the play):
  d.add_updater(lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2))
  d.add_updater(lambda m: m.set_stroke(opacity=m.get_fill_opacity()))
  self.wait(1, frozen_frame=False); self.play(Add(d, run_time=1))
Together the two halve the stroke's opacity at each call of d's updaters; Manim calls none
while d is off the scene's lists. `calls` counts calls of the second updater (one per call
of d's list). Beside it, (single): the same halving by one updater alone, a stateful updater
the admission already cuts to the lists,
  d.add_updater(lambda m: m.set_stroke(opacity=m.get_stroke_opacity() / 2)), the same scene,
whose rows show the same entry as the pair's where the two are drawn alike.

Tree: none (the pinned release only). Host: a macOS machine with the pinned Manim CE
0.20.1 env (tests/parity/README.md). Run from this directory with that env's interpreter:
<release python> -I feedback.py > feedback.out
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10


class S(Scene):
    def construct(self):
        for case in ("feedback", "single"):
            self.case(case)
            self.remove(*self.mobjects)

    def case(self, case):
        d = Dot().set_stroke(opacity=1)
        calls = [0]

        def second(m):
            calls[0] += 1
            m.set_stroke(opacity=m.get_fill_opacity())

        def single(m):
            calls[0] += 1
            m.set_stroke(opacity=m.get_stroke_opacity() / 2)

        if case == "feedback":
            d.add_updater(lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2))
            d.add_updater(second)
        else:
            d.add_updater(single)
        base = self.renderer.time
        rows, real = [], self.renderer.render

        def render(scene, time, moving):
            rows.append((self.renderer.time - base, calls[0], d.get_fill_opacity(), d.get_stroke_opacity()))
            real(scene, time, moving)

        self.renderer.render = render
        self.wait(1, frozen_frame=False)
        self.play(Add(d, run_time=1))
        self.renderer.render = real
        print(f"({case}) {len(rows)} frames; calls after the scene: {calls[0]}")
        for t, n, f, s in rows:
            print(f"  t {t:.1f}: calls {n}  fill {f:.6f}  stroke {s:.6f}")


S().render()
