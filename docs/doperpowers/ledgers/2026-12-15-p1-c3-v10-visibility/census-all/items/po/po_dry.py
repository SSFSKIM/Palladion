"""Dry scenes for the paint-order recorder (M1 for V10 and V3, C3, 2026-12-17); each scene's expected record in its
comment: the cases V3's three definitions give (as V10 states them), whether CE's order differs from the tree model's,
and whether the picture may differ (an inverted pair overlapping, both visible)."""
from manim import *  # noqa: F403


class GroupOver(Scene):  # group (absent at entry: AnimationGroup's own Group); a moved over c; differs; picture yes
    def construct(self):
        a, c, b = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT), Dot(4 * LEFT)
        self.add(a, c, b)
        self.play(AnimationGroup(a.animate.shift(0.1 * RIGHT), b.animate.shift(UP)))
        self.wait(0.2)


class GroupApart(Scene):  # group; a moved over c far away; differs; picture no
    def construct(self):
        a, c, b = Square().shift(4 * LEFT), Circle(fill_opacity=1).shift(4 * RIGHT), Dot(3 * UP)
        self.add(a, c, b)
        self.play(AnimationGroup(a.animate.shift(0.1 * RIGHT), b.animate.shift(0.1 * UP)))
        self.wait(0.2)


class LaterOverlap(Scene):  # group at play 1, differs; a later single move of a onto c (no case): picture yes, later
    def construct(self):
        a, c, b = Square().shift(4 * LEFT), Circle(fill_opacity=1).shift(3 * RIGHT), Dot(3 * UP)
        self.add(a, c, b)
        self.play(AnimationGroup(a.animate.shift(0.1 * RIGHT), b.animate.shift(0.1 * UP)))
        self.play(a.animate.move_to(c))
        self.wait(0.2)


class AnimatePresentGroup(Scene):  # group (on the scene at entry); CE moves nothing; no difference
    def construct(self):
        a, b = Square(), Dot(2 * LEFT)
        g = VGroup(a, b)
        c = Circle(fill_opacity=1).shift(0.3 * RIGHT)
        self.add(g, c)
        self.play(g.animate.shift(0.1 * RIGHT))
        self.wait(0.2)


class FreshGroup(Scene):  # fresh (members on the scene); a moved over c; differs; picture yes
    def construct(self):
        a, c = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT)
        self.add(a, c)
        self.play(FadeIn(VGroup(a, Dot(3 * LEFT))))
        self.wait(0.2)


class BesidePresent(Scene):  # beside (b on the scene, d never added); CE leaves b in place (Animation._setup_scene adds
    # an introducer's subject only when it is not on the scene); no difference
    def construct(self):
        b, c, d = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT), Dot(3 * LEFT)
        self.add(b, c)
        self.play(FadeIn(b), FadeIn(d))
        self.wait(0.2)


class BesideRemoved(Scene):  # beside (a removed before); CE puts a on top, over c: "at old slot" differs, picture yes;
    # "on top" no difference
    def construct(self):
        a, c, d = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT), Dot(3 * LEFT)
        self.add(a, c)
        self.play(FadeOut(a))
        self.play(FadeIn(a), FadeIn(d))
        self.wait(0.2)


class SingleReAddRemoved(Scene):  # no case (one subject); a removed then re-added alone: both models follow CE; none
    def construct(self):
        a, c = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT)
        self.add(a, c)
        self.play(FadeOut(a))
        self.play(FadeIn(a))
        self.wait(0.2)


class BesideRemovedApart(Scene):  # beside (a removed before), far from c: "at old slot" differs, picture no
    def construct(self):
        a, c, d = Square().shift(4 * LEFT), Circle(fill_opacity=1).shift(4 * RIGHT), Dot(3 * UP)
        self.add(a, c)
        self.play(FadeOut(a))
        self.play(FadeIn(a), FadeIn(d))
        self.wait(0.2)


class OwnedReAdd(Scene):  # no case; owned re-add: a, a member of g whose b stays on screen, re-added alone; CE puts a
    # over b, the old-slot tree keeps a under b: differs, picture yes; "on top" no difference
    def construct(self):
        a, b = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT)
        g = VGroup(a, b)
        self.add(g)
        self.play(FadeOut(a))
        self.play(FadeIn(a))
        self.wait(0.2)


class OwnerGoneReAdd(Scene):  # no case; not owned: g left the scene whole, a re-added alone goes on top in both
    def construct(self):
        a, b = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT)
        g = VGroup(a, b)
        self.add(g)
        self.play(FadeOut(g))
        self.play(FadeIn(a))
        self.wait(0.2)


class SingleReAdd(Scene):  # no case; CE leaves b in place (b is on the scene); no difference
    def construct(self):
        b, c = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT)
        self.add(b, c)
        self.play(FadeIn(b))
        self.wait(0.2)


class Invisible(Scene):  # group; a moved over c, which draws nothing; differs; picture no
    def construct(self):
        a, c, b = Square(), Circle(fill_opacity=0, stroke_opacity=0).shift(0.3 * RIGHT), Dot(4 * LEFT)
        self.add(a, c, b)
        self.play(AnimationGroup(a.animate.shift(0.1 * RIGHT), b.animate.shift(UP)))
        self.wait(0.2)


class AuthorAddBetween(Scene):  # no case; the author's add moves a over c, the tree follows; no difference
    def construct(self):
        a, c = Square(), Circle(fill_opacity=1).shift(0.3 * RIGHT)
        self.add(a, c)
        self.wait(0.2)
        self.add(a)
        self.wait(0.2)
