"""Dry scenes for the stale re-check (M1 for V10 and V11, C3, 2026-12-17), each scene's expected corrected verdict in its
comment. ArgWriter is the shape of ap1-u2c05 S13_TwoKindsOfForce (patch/2026-11-03-t195/scenes.py:2827-2835)."""
from manim import *  # noqa: F403


class ArgWriter(Scene):  # entry stale; writer "argument"; the copies refresh, drawn fresh at the last frame: not stale
    def construct(self):
        drive = ValueTracker(0.0)
        ax = Axes(x_range=[0, 10], y_range=[0, 10], x_length=4, y_length=3).shift(LEFT * 3)
        self.add(ax)
        m = Dot(radius=0.075)
        m.add_updater(lambda d: d.move_to(ax.c2p(drive.get_value(), drive.get_value())))
        self.play(FadeIn(m, scale=0.4), run_time=0.6)
        self.play(drive.animate.set_value(5), run_time=0.5)


class CapturedWriter(Scene):  # entry stale; writer "captured"; the copies stay stale, drawn stale at the last frame
    def construct(self):
        y = ValueTracker(1.5)
        arrow = always_redraw(lambda: Arrow(ORIGIN, UP * y.get_value(), buff=0))
        self.play(y.animate.set_value(0.35), run_time=0.5)
        self.play(FadeIn(arrow), run_time=0.5)


class OnListArg(Scene):  # on the list; writer "argument"; fresh throughout
    def construct(self):
        t = ValueTracker(0.0)
        m = Dot()
        m.add_updater(lambda d: d.move_to(RIGHT * t.get_value()))
        self.add(m)
        self.play(t.animate.set_value(2), run_time=0.5)
        self.play(Indicate(m), run_time=0.5)
