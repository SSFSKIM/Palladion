"""The narrowed split rule's build side against the pinned Manim CE 0.20.1 (a real Scene, dry run, 10 fps):
an outright writer and an animation on the SAME SDK property. A carrier's step writes a dot outright from
Python state, skipping dt <= 0 as the owner's helpers do; a probe added last reads the drawn value per call
(t, dt, drawn, the step's own value).
  B1  dot.move_to(pos) under dot.animate.shift(UP) mid-window (translation).
  B2  dot.move_to(pos) under MoveAlongPath(dot, line) mid-window (translation).
  B3  dot.set_color(c(t)) under Indicate(dot) mid-window (colour).
  B4  as B1, but the body pauses the step (st["run"] = False) before the play and resumes it 0.2 s after:
      a step that skips more than the boundary's dt = 0 calls.
Run: python -I split_rule_same.py, in the pinned environment."""
from manim import *
import manim
import numpy as np

config.dry_run = True
config.frame_rate = 10
out = []
r3 = lambda v: tuple(round(float(x), 3) for x in v)


class S(Scene):
    def case(self, mid, colour=False, pause=False):
        dot = Dot([0.0, 0.0, 0.0])
        st = {"x": 0.0, "t": 0.0, "run": True}
        carrier = Mobject()

        def step(m, dt):
            if dt <= 0 or not st["run"]:
                return
            st["x"] += 1.0 * dt
            st["t"] += dt
            if colour:
                dot.set_color(interpolate_color(BLUE, RED, min(1.0, st["t"])))
            else:
                dot.move_to([st["x"], 0, 0])

        carrier.add_updater(step)
        self.add(dot, carrier)
        rows = []
        p = Mobject()
        p.add_updater(lambda m, dt: rows.append((round(self.renderer.time, 2), round(float(dt), 2),
                                                 dot.get_color().to_hex() if colour else r3(dot.get_center()),
                                                 interpolate_color(BLUE, RED, min(1.0, st["t"])).to_hex() if colour
                                                 else round(st["x"], 3))))
        self.add(p)
        self.wait(0.3)
        if pause:
            st["run"] = False
        self.play(mid(dot), run_time=0.3)
        if pause:
            self.wait(0.2)
            st["run"] = True
        self.wait(0.3)
        p.clear_updaters(); carrier.clear_updaters(); self.clear()
        return rows

    def construct(self):
        out.append(("B1 move_to under dot.animate.shift(UP): (t, dt, drawn centre, step's x)", self.case(lambda d: d.animate.shift(UP))))
        out.append(("B2 move_to under MoveAlongPath(dot, Line(ORIGIN, UP*2))",
                    self.case(lambda d: MoveAlongPath(d, Line(d.get_center(), d.get_center() + UP * 2)))))
        out.append(("B3 set_color under Indicate(dot): (t, dt, drawn colour, step's colour)", self.case(lambda d: Indicate(d), colour=True)))
        out.append(("B4 as B1, step paused before the play and resumed 0.2 s after", self.case(lambda d: d.animate.shift(UP), pause=True)))


S().render()
print("manim", manim.__version__)
for name, rows in out:
    print(name)
    for r in rows:
        print("  ", r)
