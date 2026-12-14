"""Manim CE: how often the release steps a write the updater makes to another object, captured
through a closure, while a live play's copies run the updater; beside it, the same updater
writing its own argument. Per drawn frame: the scene time, every call since the last update
(x: the updater called with x itself; c: with a play's copy; and its dt), w's centre x and
x's centre x.

Every case: x = Dot() at the origin, w = Dot((0, -2, 0)), the updater attached before the
play, then self.wait(0.3, frozen_frame=False).
  captured other:  f = lambda m, dt: w.shift(RIGHT * dt), on x
  step:            f = lambda m, dt: m.shift(RIGHT * dt), on x
under each of Indicate(x, run_time=0.5), x.animate(run_time=0.5).shift(UP) and
FadeIn(x, run_time=0.5).

What the .out shows: during each play the updater runs on the play's copies of x, not on x
(no "x" call), and every copy that runs it writes w through the closure. Under Indicate and
under .animate three copies call it each frame, so w moves 0.3 a frame at 10 fps; under FadeIn
two do, so w moves 0.2 a frame. After the play x itself steps w by 0.1 a frame (from the
wait's entry, where it is called with a zero step). A step of the argument (step) is called
on each copy too, yet x moves 0.1 a frame through the play: the play carries one copy's step
into x, as this build's one step a frame does.

This build steps such a write once a frame through the play (the module's named
differences: "A write the updater makes to another object through a closure"); the release's
k copies are the frame clock's to restore (the plan's item 2: k calls under
frame_clock="manim"). The design owner's own check first ran this script; it is filed here
with this header.

Tree: none (the pinned release only). Host: the MacBook. Run from this directory in the
pinned Manim CE 0.20.1 env (tests/parity/README.md):
~/.local/share/palladion-spikes/s2/venv/bin/python -I captured_other.py > captured_other.out
"""
from manim import *

config.dry_run = True
config.frame_rate = 10
config.progress_bar = "none"
config.verbosity = "ERROR"


class S(Scene):
    def update_to_time(self, t):
        before = len(self.calls)
        super().update_to_time(t)
        new = self.calls[before:]
        self.log.append((round(t, 3), [("x" if real else "c", round(dt, 3)) for real, dt in new],
                         round(float(self.w.get_center()[0]), 6), round(float(self.x.get_center()[0]), 6)))

    def run_case(self, label, make, write):
        x, w = Dot(), Dot((0, -2, 0))
        self.x, self.w, self.calls, self.log = x, w, [], []
        self.add(x, w)
        if write == "captured other":
            def up(m, dt):
                w.shift(RIGHT * dt)
                self.calls.append((m is x, dt))
        else:
            def up(m, dt):
                m.shift(RIGHT * dt)
                self.calls.append((m is x, dt))
        x.add_updater(up)
        self.play(make(x))
        self.wait(0.3, frozen_frame=False)
        print(f"== {label} / {write}")
        for row in self.log:
            print("  t", row[0], "calls", row[1], "w.x", row[2], "x.x", row[3])
        x.clear_updaters()
        self.remove(x, w)

    def construct(self):
        for write in ("captured other", "step"):
            self.run_case("Indicate(x, run_time=0.5)", lambda x: Indicate(x, run_time=0.5), write)
            self.run_case("x.animate(run_time=0.5).shift(UP)", lambda x: x.animate(run_time=0.5).shift(UP), write)
            self.run_case("FadeIn(x, run_time=0.5)", lambda x: FadeIn(x, run_time=0.5), write)


S().render()
