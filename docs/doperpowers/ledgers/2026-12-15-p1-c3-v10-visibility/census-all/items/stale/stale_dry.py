"""Dry scenes for the stale-at-play probe (M1 for V10 and V11, C3, 2026-12-17), each scene's expected rows in its
comment. NeverAdded is the shape of ap2-u10c04 scenes.py:345-351."""
from manim import *  # noqa: F403


class NeverAdded(Scene):  # stale, never added: the arrow's tracker moves while it is off the list
    def construct(self):
        y = ValueTracker(1.5)
        force = always_redraw(lambda: Arrow(ORIGIN, UP * y.get_value(), buff=0))
        self.play(y.animate.set_value(0.35))
        self.play(GrowArrow(force))


class Removed(Scene):  # stale, removed: on the list, removed, its tracker moved, then faded back in
    def construct(self):
        y = ValueTracker(1.5)
        dot = always_redraw(lambda: Dot(RIGHT * y.get_value()))
        self.add(dot)
        self.wait(0.2)
        self.remove(dot)
        self.play(y.animate.set_value(-1.5))
        self.play(FadeIn(dot))


class OnList(Scene):  # fresh, on the list: its updater ran every frame
    def construct(self):
        y = ValueTracker(1.5)
        dot = always_redraw(lambda: Dot(RIGHT * y.get_value()))
        self.add(dot)
        self.play(y.animate.set_value(-1.5))
        self.play(Indicate(dot))


class SmallMove(Scene):  # fresh, never added: its input moved by less than a pixel
    def construct(self):
        y = ValueTracker(1.0)
        dot = always_redraw(lambda: Dot(RIGHT * y.get_value()))
        y.set_value(1.0 + 0.2 * config.frame_height / 1080)
        self.play(FadeIn(dot))


class PaintOnly(Scene):  # fresh with paint differing: the updater recolours, the points stay
    def construct(self):
        c = ValueTracker(0)
        sq = Square().add_updater(lambda m: m.set_fill(RED if c.get_value() > 0.5 else BLUE, opacity=1))
        c.set_value(1)
        self.play(FadeIn(sq))


class WritesOutside(Scene):  # unmeasured: the subject's updater moves another object on the list
    def construct(self):
        other = Dot(LEFT * 3)
        self.add(other)
        sq = Square().add_updater(lambda m: other.move_to(m.get_center() + LEFT))
        sq.shift(RIGHT)
        self.play(FadeIn(sq))
