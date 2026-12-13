"""Pinned Manim CE 0.20.1: the freeze's side of the suspension example. `a`'s opacity
follows a tracker `t` (an updater: `m.set_opacity(t.get_value())`); `t` goes 0.2 -> 1 linearly
over the 2 s play; two groups hold `a` (suspending its updating from their begin to their
finish): one 2 s from 0, one 1 s from 0.5 s in a branch of its own; then a 0.5 s wait.
Per drawn frame at 10 fps: the scene time and a's opacity. The later branch in the
release's two forms (V5's unplaced_holds.py): a Succession (finishes its member at the
hand-off, 1.5 s) and a lagged AnimationGroup (finishes its members at the play's end).
Run: ~/.local/share/palladion-spikes/s2/venv/bin/python -I release.py > release.out"""
from manim import *

config.dry_run = True
config.progress_bar = "none"
config.verbosity = "ERROR"
config.frame_rate = 10
STRUCTURAL = dict(group=Group(), suspend_mobject_updating=False)


def holding(a, n):
    return AnimationGroup(Wait(n), group=a)


class S(Scene):
    def construct(self):
        for form in ("Succession", "lagged group"):
            t = ValueTracker(0.2)
            a = Square()
            a.add_updater(lambda m, t=t: m.set_opacity(t.get_value()))
            self.add(a)
            a.update()  # the follower's value before the play: t's
            rows, real, base = [], self.renderer.render, self.renderer.time

            def render(scene, time, moving, real=real, a=a, rows=rows, base=base):
                rows.append((self.renderer.time - base, a.get_stroke_opacity()))
                real(scene, time, moving)

            self.renderer.render = render
            later = (Succession(Wait(0.5), holding(a, 1), **STRUCTURAL) if form == "Succession"
                     else AnimationGroup(Wait(0.5), holding(a, 1), lag_ratio=1, **STRUCTURAL))
            self.play(holding(a, 2), later, t.animate(rate_func=linear, run_time=2).set_value(1))
            self.wait(0.5, frozen_frame=False)
            self.renderer.render = real
            print(f"{form}: {len(rows)} frames")
            print("  " + "; ".join(f"t {x:.1f}: {o:.2f}" for x, o in rows))
            self.remove(*self.mobjects)


S().render()
