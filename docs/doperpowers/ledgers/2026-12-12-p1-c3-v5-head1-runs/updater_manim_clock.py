"""Manim CE: the two scenes of updater_items_manim_clock.py's part 2, which this build
builds under Scene(frame_clock="manim"); per drawn frame, the scene time and the x of a Dot
whose updater shifts it 4 units/s (0.4 a frame at 10 fps).
  attached by a call:     the updater added before the timeline; wait(0.5); wait(0.5)
  attached by AddUpdater: wait(0.5); the updater added; wait(0.5)
  attached by a call, frozen_frame=False: the first scene with each wait written
                          wait(0.5, frozen_frame=False), the scene the manim-clock refusal's
                          remedy drops that argument from (manim_clock_remedy_build.py)
A wait in which nothing moves is one frozen frame that calls no render, so the second
scene's first wait prints no rows (its Dot is at x 0 throughout).

Run from this directory in the pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I updater_manim_clock.py > updater_manim_clock.out
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10


class S(Scene):
    def construct(self):
        for label in ("attached by a call", "attached by AddUpdater", "attached by a call, frozen_frame=False"):
            d = Dot()
            move = lambda m, dt: m.shift(RIGHT * 4 * dt)
            self.add(d)
            rows, real, base = [], self.renderer.render, self.renderer.time

            def render(scene, time, moving, real=real, d=d, rows=rows, base=base):
                rows.append((self.renderer.time - base, d.get_x()))
                real(scene, time, moving)

            self.renderer.render = render
            kw = {"frozen_frame": False} if label.endswith("frozen_frame=False") else {}
            if label.startswith("attached by a call"):
                d.add_updater(move)
            self.wait(0.5, **kw)
            if label == "attached by AddUpdater":
                d.add_updater(move)
            self.wait(0.5, **kw)
            self.renderer.render = real
            print(f"{label}: " + "; ".join(f"t {t:.1f}: x {x:.1f}" for t, x in rows))
            self.remove(*self.mobjects)


S().render()
