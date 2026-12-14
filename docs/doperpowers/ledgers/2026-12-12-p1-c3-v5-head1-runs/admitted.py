"""Manim CE: the four forms the updater admission builds, each drawn by the pinned release;
per drawn frame, the scene time and the values the build is compared on.

The scenes (x = Dot() at the origin, y = Dot((-2, -1, 0)); m, t = ValueTracker(0)):
  (follower)  x.add_updater(lambda m: m.next_to(y, UP))
              self.play(y.animate.shift(RIGHT)); self.wait(0.5, frozen_frame=False)
  (step)      x.add_updater(lambda m, dt: m.shift(RIGHT * dt))
              self.play(y.animate.shift(RIGHT)); self.wait(0.5, frozen_frame=False)
  (counter)   t.add_updater(lambda m, dt: m.increment_value(dt))
              self.wait(1, frozen_frame=False); self.wait(0.5, frozen_frame=False)
  (copy)      m.add_updater(lambda v: v.set_value(t.get_value()))
              self.play(t.animate.set_value(3.0)); self.wait(0.5, frozen_frame=False)
A row prints x's and y's centre x for the dots, m's and t's values for the trackers.

Tree: none (the pinned release only). Host: the MacBook. Run from this directory in the
pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I admitted.py > admitted.out
Progress bars and log lines are off, so the .out is exactly what the script prints."""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10

CASES = {
    "follower": "m.next_to(y, UP) on x, y.animate.shift(RIGHT), a wait of 0.5 s",
    "step": "m.shift(RIGHT * dt) on x, y.animate.shift(RIGHT), a wait of 0.5 s",
    "counter": "m.increment_value(dt) on t, waits of 1 s and 0.5 s",
    "copy": "v.set_value(t.get_value()) on m, t.animate.set_value(3.0), a wait of 0.5 s",
}


class S(Scene):
    def construct(self):
        for case, title in CASES.items():
            x, y = Dot(), Dot(np.array([-2.0, -1.0, 0.0]))
            m, t = ValueTracker(0.0), ValueTracker(0.0)
            if case == "follower":
                x.add_updater(lambda d: d.next_to(y, UP))
            elif case == "step":
                x.add_updater(lambda d, dt: d.shift(RIGHT * dt))
            elif case == "counter":
                t.add_updater(lambda v, dt: v.increment_value(dt))
            else:
                m.add_updater(lambda v: v.set_value(t.get_value()))
            dots = case in ("follower", "step")
            self.add(*((x, y) if dots else (m, t)))
            rows, real = [], self.renderer.render
            base = self.renderer.time

            def render(scene, time, moving, real=real, rows=rows, base=base, dots=dots, x=x, y=y, m=m, t=t):
                a, b = (x.get_x(), y.get_x()) if dots else (m.get_value(), t.get_value())
                rows.append((self.renderer.time - base, a, b))
                real(scene, time, moving)

            self.renderer.render = render
            if case == "counter":
                self.wait(1, frozen_frame=False)
            else:
                self.play(y.animate.shift(RIGHT) if dots else t.animate.set_value(3.0))
            self.wait(0.5, frozen_frame=False)
            self.renderer.render = real
            names = ("x.x", "y.x") if dots else ("m", "t")
            print(f"({case}) {title}: {len(rows)} frames")
            for tt, a, b in rows:
                print(f"  t {tt:.1f}: {names[0]} {a:.4f}  {names[1]} {b:.4f}")
            self.remove(*self.mobjects)


S().render()
