"""Dry scenes for the nested co-write mirror (M1 for V10, C3, 2026-12-17): V3's S03_Triples row in both orders and the
controls; each scene's expected outcome in its comment."""
from manim import *  # noqa: F403


def _cells():
    return VGroup(*[Square(0.5, fill_opacity=0) for _ in range(9)]).arrange_in_grid(3, 3)


class TriplesFadeInLast(Scene):  # flagged: 9 nested .animate members x FadeIn(g), relation member, dominated (FadeIn last
    def construct(self):        # and covering every member's window)
        g = _cells()
        self.play(LaggedStart(*[c.animate.set_fill(opacity=0.35) for c in g], lag_ratio=0.15), FadeIn(g),
                  run_time=1.3)
        self.wait(0.5)


class TriplesFadeInFirst(Scene):  # flagged: the same pairs, not dominated (the nested members are listed last but cover
    def construct(self):         # only their own windows)
        g = _cells()
        self.play(FadeIn(g), LaggedStart(*[c.animate.set_fill(opacity=0.35) for c in g], lag_ratio=0.15),
                  run_time=1.3)
        self.wait(0.5)


class FlatPair(Scene):  # not flagged: two top-level writers of one square (the flat form, counted apart)
    def construct(self):
        s = Square()
        self.add(s)
        self.play(s.animate.shift(RIGHT), FadeToColor(s, RED))


class PointsOnly(Scene):  # not flagged: a nested Create beside a FadeIn of the same square (points-only bucket)
    def construct(self):
        s = Square()
        self.play(Succession(Wait(0.1), Create(s)), FadeIn(s))


class SequentialSuccession(Scene):  # not flagged: two writers of one square in a Succession never overlap
    def construct(self):
        s = Square()
        self.add(s)
        self.play(Succession(s.animate.shift(RIGHT), s.animate.set_fill(opacity=0.5)))


class Disjoint(Scene):  # not flagged: nested writers of different objects
    def construct(self):
        a, b = Square().shift(LEFT), Circle().shift(RIGHT)
        self.add(a, b)
        self.play(LaggedStart(a.animate.shift(UP), Wait(0.2)), b.animate.set_fill(opacity=0.3))
