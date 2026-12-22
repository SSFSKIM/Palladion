"""Dry-test scenes for admit-ratio.py's hooks (M1, 2026-12-17): one scene per trigger with its expected fire, and
negatives. No TeX. Not a record."""
from manim import *  # noqa: F403


def two(cls=Circle, **kw):
    return VGroup(*[cls(**kw).scale(0.3) for _ in range(2)]).arrange(RIGHT)


class RatioPos(Scene):  # faded copies, paint (0.5, 1) vs (1, 1): ratio
    def construct(self):
        a = two(Circle, fill_opacity=0.5, stroke_opacity=1)
        b = VGroup(*[Square(fill_opacity=1, stroke_opacity=1).scale(0.3) for _ in range(3)]).arrange(RIGHT)
        self.add(a)
        self.play(ReplacementTransform(a, b))


class RatioNeg(Scene):  # same counts: no faded copy, nothing
    def construct(self):
        a = two(Circle, fill_opacity=0.5, stroke_opacity=1)
        b = two(Square, fill_opacity=1, stroke_opacity=1)
        self.add(a)
        self.play(ReplacementTransform(a, b))


class RatioWrite(Scene):  # the S10 shape without TeX: a part a Write drew, copied into another glyph count
    def construct(self):
        t = Text("ab")
        self.play(Write(t))
        self.play(TransformFromCopy(t, Text("abcd").shift(DOWN)))


class TfcOff(Scene):  # TransformFromCopy from a copy that is not on screen
    def construct(self):
        s = Square()
        self.add(s)
        self.play(TransformFromCopy(s.copy().shift(UP), Circle()))


class LagGlyph(Scene):  # lagged leaves over multi-glyph Text
    def construct(self):
        self.play(FadeIn(Text("hello"), lag_ratio=0.2))
        self.play(Write(Text("hi").shift(DOWN)))
        self.play(FadeIn(Text("x").shift(UP)))  # no lag: not recorded


class LagForms(Scene):  # V5's lag PR's raw fields: a part, a group with another drawn member, an equation
    def construct(self):
        t = Text("abcd").shift(UP)
        self.add(t)
        self.play(FadeIn(t[1:3], lag_ratio=0.3))  # part of Text, 2 inked
        self.play(FadeIn(VGroup(Text("ab"), Dot()).shift(DOWN), lag_ratio=0.2))  # group: typeset 2, other_drawn 1
        self.play(GrowFromCenter(MathTex("x^2", "+y").shift(LEFT * 3), lag_ratio=0.1))  # an equation whole
        self.play(Create(MathTex("z").shift(RIGHT * 3), lag_ratio=0.5))  # a declaring form, one glyph
        self.play(Rotate(Text("ab").shift(DOWN * 2), PI / 4, lag_ratio=0.2))  # rotation, whole: refused
        self.play(Rotating(Text("cd").shift(DOWN * 3), run_time=0.3, lag_ratio=0.2))  # Rotating: exempt
        self.play(ApplyPointwiseFunction(lambda p: p * 1.1, t[0:2], lag_ratio=0.2))  # a warp over 2 declared glyphs
        e = MathTex("p", "q").shift(RIGHT * 2 + DOWN)
        self.add(e)
        self.play(FadeIn(e[0], lag_ratio=0.2))  # a MathTex's part, one glyph: admitted


class Reveal(Scene):  # a Create left short, then revealed again
    def construct(self):
        ln = Line(LEFT, RIGHT)
        self.play(Create(ln, rate_func=lambda t: 0.5 * t))
        self.play(Create(ln))


class GroupRate(Scene):  # a clip writer in a group with a rate function: group; a lagged linear one: holds only
    def construct(self):
        a, b, c = Square(), Circle(), Triangle().shift(UP)
        self.add(a)
        self.play(AnimationGroup(Transform(a, b), FadeIn(c), rate_func=smooth))
        self.play(LaggedStart(FadeOut(c), Indicate(a), lag_ratio=0.5))


class Succ(Scene):
    def construct(self):
        self.play(Succession(FadeIn(Square()), FadeIn(Circle()), lag_ratio=1.5))


class FadeCopied(Scene):  # the target was moved by a play before the FadeTransform
    def construct(self):
        sq, c = Square(), Circle().shift(LEFT * 3)
        self.add(sq, c)
        self.play(sq.animate.shift(RIGHT))
        self.remove(sq)
        self.play(FadeTransform(c, sq))


class FadeDelayed(Scene):
    def construct(self):
        a, b, x = Square(), Circle(), Triangle().shift(UP)
        self.add(a)
        self.play(LaggedStart(FadeIn(x), FadeTransform(a, b), lag_ratio=0.5))


class Adjacent(Scene):  # members added on their own, another object drawn between them
    def construct(self):
        a, d, b = Square().shift(LEFT), Dot(), Circle().shift(RIGHT)
        self.add(a, d, b)
        self.play(ReplacementTransform(VGroup(a, b), Triangle()))


class Bands(Scene):
    def construct(self):
        a, b = Square().shift(LEFT), Circle().shift(RIGHT)
        b.set_z_index(1)
        self.add(a, b)
        self.play(ReplacementTransform(VGroup(a, b), Triangle()))


class Stretch(Scene):
    def construct(self):
        s, t = Square(), Triangle()
        g = VGroup(s, t)
        self.add(g)
        self.play(s.animate.stretch(2, 0), Rotate(g, PI / 4))


class FadeBeside(Scene):
    def construct(self):
        a, b = two(), VGroup(*[Square().scale(0.3) for _ in range(3)]).arrange(RIGHT)
        self.add(a)
        self.play(ReplacementTransform(a, b), FadeOut(a))


class Helper(Scene):  # runtime membership: a group built by a helper, morphed into another glyph count
    def build(self):
        return VGroup(Circle(fill_opacity=0.5).scale(0.3), Square().scale(0.3)).arrange(RIGHT)

    def construct(self):
        g = self.build()
        self.add(g)
        self.play(ReplacementTransform(g, Text("abc")))


class RatioAddNeg(Scene):  # the S10 shape with the part added, not written: one paint at both ends, nothing
    def construct(self):
        t = Text("ab")
        self.add(t)
        self.play(TransformFromCopy(t, Text("abcd").shift(DOWN)))


class RatioPaint(Scene):  # an end's opacity animated before a faded-copy morph of proportional paint: ratio_paint
    def construct(self):
        a = two()
        self.add(a)
        self.play(a.animate.set_opacity(0.5))
        self.play(ReplacementTransform(a, VGroup(*[Circle().scale(0.3) for _ in range(3)])))
