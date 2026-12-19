"""Dry scenes for the morph branch's mirror (M1 for V10, C3, 2026-12-17): V5's mirror spec's positives and negatives for
P1–P4 (c3/v5-morph-after-write 3bf613cf3), each scene's expected fires in its comment."""
from manim import *  # noqa: F403


def _ends():
    return VGroup(Square()), VGroup(Circle(), Circle()).arrange(RIGHT)


class P1PosRight(Scene):  # P1, main right: a custom rate in 0..1
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=lambda t: t * t))


class P1PosStroke1(Scene):  # P1, main right: ease_out_back overshoots, but stroke alpha 1 at both ends makes L = 1
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=rate_functions.ease_out_back))


class P1PosWrong(Scene):  # P1, main wrong: stroke alpha 0.5 at both ends, so L = 0.5 and the overshoot shows (~12.7/255)
    def construct(self):
        a = VGroup(Square().set_stroke(opacity=0.5))
        b = VGroup(Circle().set_stroke(opacity=0.5), Circle().set_stroke(opacity=0.5))
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=rate_functions.ease_out_back))


class P1NegSmooth(Scene):  # nothing: a library rate
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=smooth))


class P1NegNoCopy(Scene):  # nothing: two squares into two circles, the gate shut
    def construct(self):
        a, b = VGroup(Square(), Square()).arrange(RIGHT), VGroup(Circle(), Circle()).arrange(RIGHT)
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=lambda t: t * t))


class P2PosSmoothstep(Scene):  # P2, main right
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=rate_functions.smoothstep))


class P2PosRushInto(Scene):  # P2, main right: TransformFromCopy
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(TransformFromCopy(a, b, rate_func=rate_functions.rush_into))


class P2NegNoCopy(Scene):  # nothing: the gate shut
    def construct(self):
        a, b = VGroup(Square(), Square()).arrange(RIGHT), VGroup(Circle(), Circle()).arrange(RIGHT)
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=rate_functions.smoothstep))


class P3Pos(Scene):  # P3, main wrong: an updater halves the source's fill before the morph
    def construct(self):
        s = Square(fill_opacity=1)
        self.add(s)

        def half(m, dt):  # time-based, so CE runs it over the wait
            m.set_fill(opacity=0.5)
        s.add_updater(half)
        self.wait(0.5)
        s.remove_updater(half)
        self.play(ReplacementTransform(VGroup(s), VGroup(Circle(fill_opacity=1), Circle(fill_opacity=1))))


class P3Neg(Scene):  # nothing: the updater comes after the morph
    def construct(self):
        s = Square(fill_opacity=1)
        self.add(s)
        b = VGroup(Circle(fill_opacity=1), Circle(fill_opacity=1))
        self.play(ReplacementTransform(VGroup(s), b))
        b.add_updater(lambda m: m.set_fill(opacity=0.5))
        self.wait(0.5)


class P4Pos(Scene):  # P4, main wrong: an updater gives a width-0 stroke a width before the morph
    def construct(self):
        s = Square(stroke_width=0, fill_opacity=0.5)
        self.add(s)

        def wide(m, dt):  # time-based, so CE runs it over the wait
            m.set_stroke(width=4)
        s.add_updater(wide)
        self.wait(0.5)
        s.remove_updater(wide)
        self.play(ReplacementTransform(VGroup(s), VGroup(Circle(fill_opacity=1, stroke_width=0),
                                                         Circle(fill_opacity=1, stroke_width=0))))


class P4Neg(Scene):  # nothing: the updater comes after the morph
    def construct(self):
        s = Square(stroke_width=0, fill_opacity=0.5)
        self.add(s)
        b = VGroup(Circle(fill_opacity=1, stroke_width=0), Circle(fill_opacity=1, stroke_width=0))
        self.play(ReplacementTransform(VGroup(s), b))
        b.add_updater(lambda m: m.set_stroke(width=4))
        self.wait(0.5)


class GroupRate(Scene):  # nothing: only the member's own rate counts (its smooth), not the group's
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(AnimationGroup(ReplacementTransform(a, b), rate_func=rate_functions.ease_out_back))


class Wrapped(Scene):  # P1: a wrapper of a library rate is not the library function
    def construct(self):
        a, b = _ends()
        self.add(a)
        self.play(ReplacementTransform(a, b, rate_func=squish_rate_func(smooth, 0, 0.5)))


class FrozenUpd(Scene):  # nothing fires; one frozen Wait carrying a non-time-based updater (the P3/P4 gap line)
    def construct(self):
        s = Square(fill_opacity=1)
        self.add(s)
        s.add_updater(lambda m: m.set_fill(opacity=0.5))
        self.wait(0.5)
