"""The release values (Manim CE 0.20.1) the served-read tests of C3 V5's M1b check
(`python/palladion/animation/tests/test_bake_served.py`): each scene's updater records what it
reads at every call Manim makes, each call labelled by the play or wait making it and its dt, and
the code between two plays (a `Do`'s place) records what it reads there. Runs under the pinned
release's venv, never in a test: <venv>/bin/python -I tests/parity/generators/m1b_served_release.py,
which prints one JSON line per scene (only the scenes named after it, if any).

- presence: a dot added between two one-second waits, read by another object's updater (is it on the
  scene's list?).
- removal: the same read through a FadeOut of the dot (linear, one second), then a one-second wait.
- readded: the fade, then the dot added back at once (readded_apart: a one-frame wait before that), then a
  one-second wait.
- replaced: the fade, the dot added back at once, then replaced by another dot (a ReplacementTransform, linear,
  one second), then a one-second wait.
- finish_order, finish_order_reversed: a rectangle whose updater follows a tracker in x (the follower added
  first), then one play of Indicate on it beside the tracker animated to 3 (linear, one second; reversed: the
  tracker's animation first), then a half-second wait. Manim finishes the play's animations one by one
  (scene.py:1376-1380): Indicate's finish resumes the rectangle's updating, which calls the follower.
- removal_timed_frozen: the fade of a dot whose visibility also reads `time + k > 0.5`, a frozen one-frame wait,
  k set to 0 at once, then a one-second wait (the read: on the scene's list, and that predicate).
- between_frozen: `time + t`, t ramped to 1 and then to 2 (linear, one second each) with a frozen one-frame wait
  between, then a half-second wait.
- time_left_mul: time_left with `time * t` in place of `time + t`.
- time_left: `time + t`, t a tracker at 0 that a play starts to move right after a one-second wait,
  read by an updater and by the code between the wait and the play.
- replaced_never_added, add_at_replacement_start, add_at_replacement_end: what the scene draws at each call (each
  mobject on its list but the recorder's, with its x) through a ReplacementTransform (linear, one second) of a dot
  at x = -2 into one at x = 2 between two one-second waits: the source never added; added at once just before the
  transform (the same instant as its begin); added before it and added back at once just after it (the same
  instant as its clean-up). The frame drawn is the one after the frame loop's updater calls (scene.py:1366-1367).
- fade_in: whether a square (its fill 0.5) is on the scene's list, and its fill and stroke opacity, through a
  FadeIn of it (linear, one second) between two one-second waits.
- fade, fade_group: the fill and stroke opacity of a square set to a fill of 0.5, then faded out
  (linear, one second), alone or as the member of a group the fade takes; fade_apart, fade_group_apart: with a
  one-frame wait between the two plays.
- fade_in_smooth, fade_out_smooth: fade_in at the fade's default rate (smooth), and the same square (on the list
  from the start) faded out at the default rate, between two one-second waits.
- set_at_once: a tracker at 0, set to 5 in the code between a one-second wait and a 0.1 s wait (a set at once),
  read by an updater at every call and by the code after the short wait (a `Do`'s place), then a half-second wait.
- tms_length: the length of a group (a square and a circle) and whether it is on the scene's list, through a
  TransformMatchingShapes of it into a group of a shifted circle and a square (linear, one second) between two
  one-second waits.
- shift_separated: tests/parity/goldens/m1b_v13_shift_separated.jsonl's scene (a dot shifted right twice, 0.3 s
  each at the default rate, a 0.1 s wait between, another dot's updater following its x), its x at each call.
- set_fill_zero, set_fill_one: a square's fill and stroke opacity at each call through `.animate.set_fill` from a
  fill of 0.5 to opacity 0 and to 1 (linear, one second), then a half-second wait: the edges of the opacity range.
- set_value_zero, set_value_negative, set_value_large: a tracker's value at each call through `.animate.set_value`
  (the default rate, one second) from 1 to 0, from 0 to -3 and from 0 to 1e6, then a half-second wait: the target
  at zero, below it and far from it.
- set_fill_dot_linear, set_fill_dot_smooth, set_fill_dot_zero, set_fill_dot_one: set_fill_zero's reads with a dot
  (its fill 0.5) in place of the square, to opacity 0.2 at linear and at the default rate, and to 0 and 1 at the
  default rate.
- fade_out_dot_smooth, fade_in_dot_smooth: fade_out_smooth and fade_in_smooth with a dot (its fill 0.5) in place of
  the square.
- shift_square: shift_separated's first shift and wait with a square in place of the shifted dot.

Each scene's line also holds `plays`: what the release played and called as it ran the scene, read off its own
objects (tests/parity/generators/_ce_plays.py), the records the served-read admission is derived from."""

import json
import sys
from pathlib import Path

from manim import BLUE, DOWN, LEFT, RIGHT, UP, Circle, Dot, FadeIn, FadeOut, Indicate, Rectangle, ReplacementTransform, \
    Scene, Square, TransformMatchingShapes, ValueTracker, VGroup, Wait, config, linear

sys.path.insert(0, str(Path(__file__).resolve().parent))  # the release's venv runs this with -I
from _ce_plays import recording  # noqa: E402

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


class Readded(_Recording):
    apart = False

    def construct(self):
        dot, m = Dot(), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=dot in self.mobjects))
        self.add(dot, m)
        self.segment("fade", lambda: self.play(FadeOut(dot), run_time=1, rate_func=linear))
        if self.apart:
            self.segment("gap", lambda: self.wait(0.1))
        self.segment("add", lambda: self.add(dot))
        self.segment("wait", lambda: self.wait(1))


class ReaddedApart(Readded):
    apart = True


class Replaced(_Recording):
    def construct(self):
        dot, target, m = Dot(), Dot().shift(2 * RIGHT), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=dot in self.mobjects))
        self.add(dot, m)
        self.segment("fade", lambda: self.play(FadeOut(dot), run_time=1, rate_func=linear))
        self.segment("add", lambda: self.add(dot))
        self.segment("replace", lambda: self.play(ReplacementTransform(dot, target), run_time=1, rate_func=linear))
        self.segment("wait", lambda: self.wait(1))


class _Drawn(_Recording):
    """Records what the scene draws at each call: every mobject on its list but the recorder, by name, with its x."""

    def drawn(self, m, names):
        return [[names.get(id(mob), "?"), round(float(mob.get_x()), 9)] for mob in self.mobjects
                if mob is not m and mob.has_points()]  # a wait's empty mobject draws nothing

    def construct(self):
        a, b, m = Dot().shift(2 * LEFT), Dot().shift(2 * RIGHT), Dot().shift(3 * DOWN)
        names = {id(a): "a", id(b): "b"}
        m.add_updater(lambda mob, dt: self.note(dt=dt, drawn=self.drawn(m, names)))
        self.add(*([a, m] if self.mode == "end" else [m]))
        self.segment("wait1", lambda: self.wait(1))
        if self.mode == "start":
            self.segment("add", lambda: self.add(a))
        self.segment("replace", lambda: self.play(ReplacementTransform(a, b), run_time=1, rate_func=linear))
        if self.mode == "end":
            self.segment("add", lambda: self.add(a))
        self.segment("wait2", lambda: self.wait(1))


class ReplacedNeverAdded(_Drawn):
    mode = "never"


class AddAtReplacementStart(_Drawn):
    mode = "start"


class AddAtReplacementEnd(_Drawn):
    mode = "end"


class FadeInRead(_Recording):
    def construct(self):
        a, m = Square().set_fill(BLUE, opacity=0.5), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=a in self.mobjects, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(m)
        self.segment("wait1", lambda: self.wait(1))
        self.segment("fade_in", lambda: self.play(FadeIn(a), run_time=1, rate_func=linear))
        self.segment("wait2", lambda: self.wait(1))


class FadeInSmooth(_Recording):
    def construct(self):
        a, m = Square().set_fill(BLUE, opacity=0.5), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=a in self.mobjects, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(m)
        self.segment("wait1", lambda: self.wait(1))
        self.segment("fade_in", lambda: self.play(FadeIn(a), run_time=1))
        self.segment("wait2", lambda: self.wait(1))


class FadeOutSmooth(_Recording):
    def construct(self):
        a, m = Square().set_fill(BLUE, opacity=0.5), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=a in self.mobjects, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(a, m)
        self.segment("wait1", lambda: self.wait(1))
        self.segment("fade_out", lambda: self.play(FadeOut(a), run_time=1))
        self.segment("wait2", lambda: self.wait(1))


class SetAtOnce(_Recording):
    def construct(self):
        t, m = ValueTracker(0.0), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, value=t.get_value()))
        self.add(m)
        self.segment("wait1", lambda: self.wait(1))
        self.segment("set", lambda: t.set_value(5.0))
        self.segment("wait2", lambda: self.wait(0.1))
        self.where = "do"
        self.note(value=t.get_value())
        self.segment("wait3", lambda: self.wait(0.5))


class TmsLength(_Recording):  # TransformMatchingShapes groups its shapes in an order that varies between runs: before it
    # enters a name table (bake._names), the recording must first put the members of its subject in a canonical order
    def construct(self):
        src, m = VGroup(Square(1.0), Circle()), Dot()
        target = VGroup(Circle().shift(2 * RIGHT), Square(1.0))
        m.add_updater(lambda mob, dt: self.note(dt=dt, length=len(src), present=src in self.mobjects))
        self.add(src, m)
        self.segment("wait1", lambda: self.wait(1))
        self.segment("tms", lambda: self.play(TransformMatchingShapes(src, target), run_time=1, rate_func=linear))
        self.segment("wait2", lambda: self.wait(1))


class FinishOrder(_Recording):
    reversed = False

    def construct(self):
        t, r = ValueTracker(0.0), Rectangle()
        r.add_updater(lambda mob, dt: (self.note(dt=dt, t=float(t.get_value())), mob.set_x(t.get_value())))
        self.add(r)
        anims = [Indicate(r), t.animate.set_value(3.0)]
        if self.reversed:
            anims.reverse()
        self.segment("play", lambda: self.play(*anims, run_time=1, rate_func=linear))
        self.segment("wait", lambda: self.wait(0.5))


class FinishOrderReversed(FinishOrder):
    reversed = True


class RemovalTimedFrozen(_Recording):
    def construct(self):
        dot, m, k = Dot(), Dot(), ValueTracker(1.0)
        m.add_updater(lambda mob, dt: self.note(dt=dt, on=bool(dot in self.mobjects
                                                and self.renderer.time + k.get_value() > 0.5)))
        self.add(dot, m)
        self.segment("fade", lambda: self.play(FadeOut(dot), run_time=1, rate_func=linear))
        self.segment("frozen", lambda: self.play(Wait(run_time=0.1, frozen_frame=True)))
        self.segment("set", lambda: k.set_value(0.0))
        self.segment("wait", lambda: self.wait(1))


class BetweenFrozen(_Recording):
    def construct(self):
        t, m = ValueTracker(0.0), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, time=self.renderer.time, u=self.renderer.time + t.get_value()))
        self.add(m)
        self.segment("ramp1", lambda: self.play(t.animate.set_value(1.0), run_time=1, rate_func=linear))
        self.segment("frozen", lambda: self.play(Wait(run_time=0.1, frozen_frame=True)))
        self.segment("ramp2", lambda: self.play(t.animate.set_value(2.0), run_time=1, rate_func=linear))
        self.segment("wait", lambda: self.wait(0.5))


class TimeLeftMul(_Recording):
    def construct(self):
        t, m = ValueTracker(0.0), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, time=self.renderer.time, u=self.renderer.time * t.get_value()))
        self.add(m)
        self.segment("wait1", lambda: self.wait(1))
        self.where = "do"
        self.note(time=self.renderer.time, u=self.renderer.time * t.get_value())
        self.segment("ramp", lambda: self.play(t.animate.set_value(1.0), run_time=1, rate_func=linear))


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
    apart = False

    def construct(self):
        a, m = Square().set_fill(BLUE, opacity=1.0), Dot()
        subject = VGroup(a) if self.group else a
        m.add_updater(lambda mob, dt: self.note(dt=dt, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(subject, m)
        self.segment("set_fill", lambda: self.play(a.animate.set_fill(opacity=0.5), run_time=1, rate_func=linear))
        if self.apart:
            self.segment("gap", lambda: self.wait(0.1))
        self.segment("fade", lambda: self.play(FadeOut(subject), run_time=1, rate_func=linear))
        self.segment("wait", lambda: self.wait(0.5))


class FadeGroup(Fade):
    group = True


class ShiftSeparated(_Recording):
    def construct(self):
        a, b = Dot(), Dot().shift(UP)

        def follow(mob, dt):
            x = float(a.get_x())
            mob.set_x(x)
            self.note(dt=dt, x=x)

        b.add_updater(follow)
        self.add(a, b)
        self.segment("shift1", lambda: self.play(a.animate.shift(RIGHT), run_time=0.3))
        self.segment("gap", lambda: self.wait(0.1))
        self.segment("shift2", lambda: self.play(a.animate.shift(RIGHT), run_time=0.3))


class SetFillEdge(_Recording):
    opacity = 0.0

    def construct(self):
        a, m = Square().set_fill(BLUE, opacity=0.5), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(a, m)
        self.segment("set_fill", lambda: self.play(a.animate.set_fill(opacity=self.opacity), run_time=1,
                                                   rate_func=linear))
        self.segment("wait", lambda: self.wait(0.5))


class SetFillOne(SetFillEdge):
    opacity = 1.0


class SetFillDot(_Recording):
    opacity, rate = 0.2, staticmethod(linear)

    def construct(self):
        a, m = Dot().set_fill(BLUE, opacity=0.5), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(a, m)
        kw = {} if self.rate is None else {"rate_func": self.rate}
        self.segment("set_fill", lambda: self.play(a.animate.set_fill(opacity=self.opacity), run_time=1, **kw))
        self.segment("wait", lambda: self.wait(0.5))


class SetFillDotSmooth(SetFillDot):
    rate = None


class SetFillDotZero(SetFillDot):
    opacity, rate = 0.0, None


class SetFillDotOne(SetFillDot):
    opacity, rate = 1.0, None


class FadeDotSmooth(_Recording):
    fade_in = False

    def construct(self):
        a, m = Dot().set_fill(BLUE, opacity=0.5), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, present=a in self.mobjects, fill=float(a.get_fill_opacity()),
                                                stroke=float(a.get_stroke_opacity())))
        self.add(*([m] if self.fade_in else [a, m]))
        self.segment("wait1", lambda: self.wait(1))
        self.segment("fade", lambda: self.play((FadeIn if self.fade_in else FadeOut)(a), run_time=1))
        self.segment("wait2", lambda: self.wait(1))


class FadeInDotSmooth(FadeDotSmooth):
    fade_in = True


class ShiftSquare(_Recording):
    def construct(self):
        a, b = Square(), Dot().shift(UP)

        def follow(mob, dt):
            x = float(a.get_x())
            mob.set_x(x)
            self.note(dt=dt, x=x)

        b.add_updater(follow)
        self.add(a, b)
        self.segment("shift", lambda: self.play(a.animate.shift(RIGHT), run_time=0.3))
        self.segment("wait", lambda: self.wait(0.1))


class SetValueEdge(_Recording):
    start, target = 1.0, 0.0

    def construct(self):
        t, m = ValueTracker(self.start), Dot()
        m.add_updater(lambda mob, dt: self.note(dt=dt, value=float(t.get_value())))
        self.add(m)
        self.segment("ramp", lambda: self.play(t.animate.set_value(self.target), run_time=1))
        self.segment("wait", lambda: self.wait(0.5))


class SetValueNegative(SetValueEdge):
    start, target = 0.0, -3.0


class SetValueLarge(SetValueEdge):
    start, target = 0.0, 1e6


class FadeApart(Fade):
    apart = True


class FadeGroupApart(Fade):
    group = apart = True


if __name__ == "__main__":
    import manim

    config.dry_run = True
    config.disable_caching = True
    config.verbosity = "ERROR"
    config.progress_bar = "none"
    config.frame_rate = FPS
    for name, cls in (("presence", Presence), ("removal", Removal), ("readded", Readded),
                      ("readded_apart", ReaddedApart), ("replaced", Replaced),
                      ("finish_order", FinishOrder), ("finish_order_reversed", FinishOrderReversed),
                      ("removal_timed_frozen", RemovalTimedFrozen),
                      ("between_frozen", BetweenFrozen), ("time_left", TimeLeft), ("time_left_mul", TimeLeftMul),
                      ("fade", Fade), ("fade_group", FadeGroup), ("fade_apart", FadeApart),
                      ("fade_group_apart", FadeGroupApart), ("replaced_never_added", ReplacedNeverAdded),
                      ("add_at_replacement_start", AddAtReplacementStart),
                      ("add_at_replacement_end", AddAtReplacementEnd), ("fade_in", FadeInRead),
                      ("tms_length", TmsLength), ("fade_in_smooth", FadeInSmooth),
                      ("fade_out_smooth", FadeOutSmooth), ("set_at_once", SetAtOnce),
                      ("shift_separated", ShiftSeparated), ("set_fill_zero", SetFillEdge), ("set_fill_one", SetFillOne),
                      ("set_value_zero", SetValueEdge), ("set_value_negative", SetValueNegative),
                      ("set_value_large", SetValueLarge), ("set_fill_dot_linear", SetFillDot),
                      ("set_fill_dot_smooth", SetFillDotSmooth), ("set_fill_dot_zero", SetFillDotZero),
                      ("set_fill_dot_one", SetFillDotOne), ("fade_out_dot_smooth", FadeDotSmooth),
                      ("fade_in_dot_smooth", FadeInDotSmooth), ("shift_square", ShiftSquare)):
        if sys.argv[1:] and name not in sys.argv[1:]:  # the scenes named, if any
            continue
        s = cls()
        with recording(s) as plays:
            s.render()
        print(json.dumps({"scene": name, "release": manim.__version__, "fps": FPS, "calls": s.rec, "plays": plays}))
