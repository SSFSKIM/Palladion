"""Dry scenes for the restoring-remover-in-a-group recorder (M1 for V10 and V3, C3, 2026-12-17); each scene's expected
record in its comment ("meets" as rr_summary.py reads the predicate)."""
from manim import *  # noqa: F403


class SiblingAfter(Scene):  # meets (a): FadeOut(a) ends at 0.5 of the group's 1.0; Indicate(a) in the group runs to 1.0
    def construct(self):
        a = Square()
        self.add(a)
        self.play(AnimationGroup(FadeOut(a, run_time=0.5), Indicate(a, run_time=1.0)))
        self.wait(0.2)


class LaterPlay(Scene):  # meets (b): FadeOut(a) real 0-1.0 of the group's 1.5; a later FadeIn(a), relation same
    def construct(self):
        a, b = Square(), Circle()
        self.add(a, b)
        self.play(LaggedStart(FadeOut(a), FadeOut(b), lag_ratio=0.5), run_time=1.5)
        self.play(FadeIn(a))


class LaterAddHolder(Scene):  # meets (b): a later author add of a VGroup holding a, relation holds it
    def construct(self):
        a, b = Square(), Circle()
        self.add(a, b)
        self.play(LaggedStart(FadeOut(a), FadeOut(b), lag_ratio=0.5))
        self.add(VGroup(a, Dot()))
        self.wait(0.2)


class NoLaterUse(Scene):  # does not meet: FadeOut(a) ends before the group, nothing uses a later
    def construct(self):
        a, b = Square(), Circle()
        self.add(a, b)
        self.play(LaggedStart(FadeOut(a), FadeOut(b), lag_ratio=0.5))
        self.wait(0.2)


class EndsWithGroup(Scene):  # does not meet: the only nested remover ends with its group (the later FadeIn is beside it)
    def construct(self):
        a = Square()
        self.add(a)
        self.play(AnimationGroup(FadeOut(a)))
        self.play(FadeIn(a))


class SmoothGroup(Scene):  # meets (b): rate_func=smooth on the group; FadeOut(a)'s group time 0-1 of 1.5 maps back
    def construct(self):     # through smooth (real end above 1.0 of 1.5); a later Indicate(a)
        a, b = Square(), Circle()
        self.add(a, b)
        self.play(LaggedStart(FadeOut(a), FadeOut(b), lag_ratio=0.5, rate_func=smooth, run_time=1.5))
        self.play(Indicate(a))


class MapAndMember(Scene):  # meets (b): LaggedStartMap(FadeOut, g); a later play of g's first member, relation same
    def construct(self):
        g = VGroup(Square(), Circle(), Triangle())
        self.add(g)
        self.play(LaggedStartMap(FadeOut, g, lag_ratio=0.5))
        self.play(FadeIn(g[0]))


class FlashBeside(Scene):  # does not meet: ShowPassingFlash of a copy (a remover) ends before the group; never used
    def construct(self):
        a = Square()
        self.add(a)
        self.play(AnimationGroup(ShowPassingFlash(a.copy().set_color(YELLOW), run_time=0.5),
                                 a.animate(run_time=1.0).shift(RIGHT)))
        self.wait(0.2)


class ChangeSpeedFade(Scene):  # ChangeSpeed wrapping a FadeOut, nested: listed by its wrapped class; is_remover recorded
    def construct(self):
        a, b = Square(), Circle()
        self.add(a, b)
        self.play(AnimationGroup(ChangeSpeed(FadeOut(a), speedinfo={0.5: 2}), Indicate(b, run_time=2.0)))
        self.play(FadeIn(a))
