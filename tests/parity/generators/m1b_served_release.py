"""The release values (Manim CE 0.20.1) the served-read tests of C3 V5's M1b check
(`python/palladion/animation/tests/test_bake_served.py`): each scene's updater records what it
reads at every call Manim makes, each call labelled by the play or wait making it and its dt, and
the code between two plays (a `Do`'s place) records what it reads there. Runs under the pinned
release's venv, never in a test: <venv>/bin/python -I tests/parity/generators/m1b_served_release.py,
which prints one JSON line per scene.

- presence: a dot added between two one-second waits, read by another object's updater (is it on the
  scene's list?).
- removal: the same read through a FadeOut of the dot (linear, one second), then a one-second wait.
- time_left: `time + t`, t a tracker at 0 that a play starts to move right after a one-second wait,
  read by an updater and by the code between the wait and the play.
- fade, fade_group: the fill and stroke opacity of a square set to a fill of 0.5, then faded out
  (linear, one second), alone or as the member of a group the fade takes."""

import json

from manim import BLUE, Dot, FadeOut, Scene, Square, ValueTracker, VGroup, config, linear

FPS = 10


class _Recording(Scene):
    def setup(self):
        self.rec, self.where = [], None

    def segment(self, label, fn):
        self.where = label
        fn()

    def note(self, **kw):
        self.rec.append({"in": self.where, **kw})


class Presence(_Recording):
    def construct(self):
        dot, m = Dot(), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=dot in self.mobjects))
        self.add(m)
        self.segment("wait1", lambda: self.wait(1))
        self.segment("add", lambda: self.add(dot))
        self.segment("wait2", lambda: self.wait(1))


class Removal(_Recording):
    def construct(self):
        dot, m = Dot(), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=dot in self.mobjects))
        self.add(dot, m)
        self.segment("fade", lambda: self.play(FadeOut(dot), run_time=1, rate_func=linear))
        self.segment("wait", lambda: self.wait(1))


class TimeLeft(_Recording):
    def construct(self):
        t, m = ValueTracker(0.0), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, time=self.renderer.time, u=self.renderer.time + t.get_value()))
        self.add(m)
        self.segment("wait1", lambda: self.wait(1))
        self.where = "do"
        self.note(time=self.renderer.time, u=self.renderer.time + t.get_value())
        self.segment("ramp", lambda: self.play(t.animate.set_value(1.0), run_time=1, rate_func=linear))


class Fade(_Recording):
    group = False

    def construct(self):
        a, m = Square().set_fill(BLUE, opacity=1.0), Dot()
        subject = VGroup(a) if self.group else a
        m.add_updater(lambda mob, dt: self.note(dt=dt, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(subject, m)
        self.segment("set_fill", lambda: self.play(a.animate.set_fill(opacity=0.5), run_time=1, rate_func=linear))
        self.segment("fade", lambda: self.play(FadeOut(subject), run_time=1, rate_func=linear))
        self.segment("wait", lambda: self.wait(0.5))


class FadeGroup(Fade):
    group = True


if __name__ == "__main__":
    import manim

    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    config.frame_rate = FPS
    for name, cls in (("presence", Presence), ("removal", Removal), ("time_left", TimeLeft), ("fade", Fade),
                      ("fade_group", FadeGroup)):
        s = cls()
        s.render()
        print(json.dumps({"scene": name, "release": manim.__version__, "fps": FPS, "calls": s.rec}))
