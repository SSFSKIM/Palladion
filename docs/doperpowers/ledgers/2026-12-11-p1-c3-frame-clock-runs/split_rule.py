"""The narrowed split rule against the pinned Manim CE 0.20.1: a real Scene, dry run, 10 fps. When an
animation writes what a step writes within or between the step's windows, does the drawn value after it
depend on the animation's end (state 2), or only on the step? Each case prints, per updater call of a probe
added last (so it reads after every updater and the frame's interpolation): renderer time, dt, the drawn
value, and the step's own Python value where the step keeps one. Run: python -I split_rule.py, in the pinned
environment.
  A1  gas-like: a carrier's step writes member dots' positions outright from Python state (pos += v*dt;
      dot.move_to(pos)), skipping dt <= 0 as the owner's helpers do; Indicate(dots[0]) mid-window.
  A1b the same step without the dt <= 0 skip.
  A2  the same step (with the skip); dots.animate.set_opacity(0.3) mid-window (the owner's s.mobs case).
  A3  a step that reads its own previous value (m.shift(RIGHT*v*dt), the updater on m); m.animate.shift(UP)
      mid-window, which suspends it (within the window).
  A4  the same step removed before m.animate.shift(UP) and added again after it (between two windows)."""
from manim import *
import manim
import numpy as np

config.dry_run = True
config.frame_rate = 10
out = []
r3 = lambda v: tuple(round(float(x), 3) for x in v)


def probe(scene, label, read):
    rows = []
    p = Mobject()
    p.add_updater(lambda m, dt: rows.append((round(scene.renderer.time, 2), round(float(dt), 2), read())))
    scene.add(p)
    return rows, p


class S(Scene):
    def gas(self, skip, mid):
        dots = VGroup(*(Dot([x, 0, 0]) for x in (-2.0, 0.0, 2.0)))
        st = {"pos": np.array([[-2.0, 0.0], [0.0, 0.0], [2.0, 0.0]]), "vel": np.array([[1.0, 0.5], [0.0, 1.0], [-1.0, 0.0]])}
        carrier = Mobject()

        def step(m, dt):
            if skip and dt <= 0:
                return
            st["pos"] += st["vel"] * dt
            for i, d in enumerate(dots):
                d.move_to([*st["pos"][i], 0])

        carrier.add_updater(step)
        self.add(dots, carrier)
        rows, p = probe(self, "", lambda: (r3(dots[0].get_center()), round(float(dots[0].width), 3),
                                          round(float(dots[0].get_fill_opacity()), 3), r3([*st["pos"][0], 0])))
        self.wait(0.3)
        self.play(mid(dots), run_time=0.3)
        self.wait(0.3)
        p.clear_updaters(); carrier.clear_updaters(); self.clear()
        return rows

    def own(self, between):
        m = Dot([0.0, 0.0, 0.0])
        step = lambda mob, dt: mob.shift(RIGHT * 1.0 * dt)
        m.add_updater(step)
        self.add(m)
        rows, p = probe(self, "", lambda: r3(m.get_center()))
        self.wait(0.3)
        if between:
            m.remove_updater(step)
        self.play(m.animate.shift(UP), run_time=0.3)
        if between:
            m.add_updater(step)
        self.wait(0.3)
        p.clear_updaters(); m.clear_updaters(); self.clear()
        return rows

    def construct(self):
        out.append(("A1 gas, Indicate(dots[0]), skip dt<=0: (t, dt, (drawn centre, width, fill), step's pos)",
                    self.gas(True, lambda d: Indicate(d[0]))))
        out.append(("A1b gas, Indicate(dots[0]), no skip", self.gas(False, lambda d: Indicate(d[0]))))
        out.append(("A2 gas, dots.animate.set_opacity(0.3), skip dt<=0", self.gas(True, lambda d: d.animate.set_opacity(0.3))))
        out.append(("A3 own value, m.animate.shift(UP) within the window: (t, dt, drawn centre)", self.own(False)))
        out.append(("A4 own value, removed before m.animate.shift(UP), added after", self.own(True)))


S().render()
print("manim", manim.__version__)
for name, rows in out:
    print(name)
    for r in rows:
        print("  ", r)
