"""Dry scenes for the copies mirror (M1 for V10, C3, 2026-12-17): V5's k1-predicates.md synthetic cases in CE calls
(the SDK's `.always.f(args)` is Manim's `always(obj.f, args)`); each scene's expected outcome in its comment."""
from manim import *  # noqa: F403


class I2Pos(Scene):  # I2: a live copy of a follower whose source was suspended and resumed; main wrong
    def construct(self):
        a = Square()
        a.add_updater(lambda m: m.set_opacity(0.8))
        a.suspend_updating()
        a.resume_updating()
        b = a.copy().shift(RIGHT)
        self.add(b)
        self.play(FadeOut(b))


class I2NegCleared(Scene):  # nothing: the copy's updaters cleared before the play
    def construct(self):
        a = Square()
        a.add_updater(lambda m: m.set_opacity(0.8))
        a.suspend_updating()
        a.resume_updating()
        b = a.copy().shift(RIGHT)
        b.clear_updaters()
        self.add(b)
        self.play(FadeOut(b))


class I2NegNoUpdater(Scene):  # nothing: no updater on a
    def construct(self):
        a = Square()
        a.suspend_updating()
        a.resume_updating()
        b = a.copy().shift(RIGHT)
        self.add(b)
        self.play(FadeOut(b))


class I3Pos(Scene):  # I3: a one-frame FadeIn of a constant-opacity follower; main wrong
    def construct(self):
        sq = Square()
        always(sq.set_opacity, 0.8)
        self.play(FadeIn(sq, run_time=1 / config.frame_rate))


class I3Neg(Scene):  # nothing: a one-frame recolour of a place follow of a still dot
    def construct(self):
        dot, sq = Dot(RIGHT), Square()
        self.add(dot, sq)
        always(sq.move_to, dot)
        self.play(sq.animate(run_time=1 / config.frame_rate).set_color(RED))


class I4PosAlways(Scene):  # I4: FadeTransform into a follower
    def construct(self):
        a, b = Square(), Circle().shift(RIGHT)
        always(b.set_opacity, 0.8)
        self.add(a)
        self.play(FadeTransform(a, b))


class I4PosSuspended(Scene):  # I4: FadeTransform into a suspended place follow (main wrong: the ghost moves)
    def construct(self):
        a, b, dot = Square(), Circle().shift(RIGHT), Dot(UP * 2)
        self.add(a, dot)
        b.add_updater(lambda m: m.move_to(dot))
        b.suspend_updating()
        self.play(FadeTransform(a, b))
        b.resume_updating()


class I4Neg(Scene):  # nothing: no updater on either
    def construct(self):
        a, b = Square(), Circle().shift(RIGHT)
        self.add(a)
        self.play(FadeTransform(a, b))


class I5Pos(Scene):  # I5: a stepped fill setter on a group member's .animate target; main wrong
    def construct(self):
        sq = Square()
        self.add(sq)
        sq.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
        self.play(AnimationGroup(sq.animate.set_fill(opacity=0)))


class I5NegSuspended(Scene):  # nothing: suspended before the line
    def construct(self):
        sq = Square()
        self.add(sq)
        sq.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
        sq.suspend_updating()
        self.play(AnimationGroup(sq.animate.set_fill(opacity=0)))


class I5NegFlat(Scene):  # nothing: the same played without a group
    def construct(self):
        sq = Square()
        self.add(sq)
        sq.add_updater(lambda m: m.set_fill(opacity=0.8), call_updater=True)
        self.play(sq.animate.set_fill(opacity=0))


class C1Pos(Scene):  # C1/C4: a constant opacity restored by the author's resume; main wrong
    def construct(self):
        sq = Square()
        self.add(sq)
        always(sq.set_opacity, 0.8)
        sq.suspend_updating()
        self.play(sq.animate.set_opacity(0))
        sq.resume_updating()
        self.wait()


class C1PosTracker(Scene):  # C1/C4: a tracker's constant set_value restored at its resume
    def construct(self):
        t, sq = ValueTracker(0.5), Square()
        self.add(sq)
        always(t.set_value, 0.8)
        sq.add_updater(lambda m: m.set_opacity(t.get_value()))
        t.suspend_updating()
        self.play(t.animate.set_value(0))
        t.resume_updating()
        self.wait()


class C1NegFadeOut(Scene):  # nothing refused: the square is faded out (taken off), then added back
    def construct(self):
        sq = Square()
        self.add(sq)
        always(sq.set_opacity, 0.8)
        self.play(FadeOut(sq))
        self.add(sq)
        self.wait()


class C1NegCleared(Scene):  # nothing: the follow cleared before the play
    def construct(self):
        sq = Square()
        self.add(sq)
        always(sq.set_opacity, 0.8)
        sq.clear_updaters()
        sq.suspend_updating()
        self.play(sq.animate.set_opacity(0))
        sq.resume_updating()
        self.wait()


class C1NegPlace(Scene):  # apart, not refused: a place follow of a moving dot
    def construct(self):
        sq, dot = Square(), Dot(RIGHT)
        self.add(sq, dot)
        always(sq.move_to, dot)
        sq.suspend_updating()
        self.play(sq.animate.shift(UP), dot.animate.shift(LEFT))
        sq.resume_updating()
        self.wait()


class C1Stepped(Scene):  # apart, not refused: the stepped add_updater cousin
    def construct(self):
        sq = Square()
        self.add(sq)
        sq.add_updater(lambda m: m.set_opacity(0.8))
        sq.suspend_updating()
        self.play(sq.animate.set_opacity(0))
        sq.resume_updating()
        self.wait()


class C6Pos(Scene):  # C6: the follow's object moves before the writer's hand-off in a Succession; main wrong
    def construct(self):
        dot, sq = Dot(RIGHT), Square()
        self.add(dot, sq)
        always(sq.move_to, dot)
        sq.suspend_updating()
        self.play(Succession(dot.animate.shift(RIGHT), sq.animate.shift(UP)))


class C6Neg(Scene):  # nothing: the dot only recolours first
    def construct(self):
        dot, sq = Dot(RIGHT), Square()
        self.add(dot, sq)
        always(sq.move_to, dot)
        sq.suspend_updating()
        self.play(Succession(dot.animate.set_color(RED), sq.animate.shift(UP)))


# ---- the plain-rule round's rows (5b5a44630's spec), recorded as facts; each comment says what the facts should show
class G1PosGrowArrow(Scene):  # a class outside the placed list over a .always follower; updaters change frames
    def construct(self):
        a = Arrow(LEFT, RIGHT)
        a.always.set_opacity(0.8)
        self.play(GrowArrow(a), run_time=0.5)


class G1PosFadeTransform(Scene):  # FadeTransform into a stepped follower
    def construct(self):
        a, b = Square(), Circle().shift(RIGHT)
        d = Dot(UP)
        b.add_updater(lambda m: m.move_to(d))
        self.add(a, d)
        self.play(FadeTransform(a, b), d.animate.shift(RIGHT), run_time=0.5)


class Glow(Animation):  # an author's subclass of Manim's Animation
    def interpolate_mobject(self, alpha):
        self.mobject.set_stroke(width=2 + 4 * alpha)


class G1PosAuthorClass(Scene):  # Glow on a follower: no Manim class below Animation
    def construct(self):
        s = Square()
        s.always.set_fill(RED, opacity=0.5)
        self.add(s)
        self.play(Glow(s), run_time=0.5)


class G1Neg(Scene):  # the same classes with no updater anywhere: no carrier, no facts row
    def construct(self):
        a, b = Square(), Circle()
        self.play(GrowArrow(Arrow(LEFT, RIGHT)), FadeTransform(a, b), run_time=0.5)


class AuthorCreate(FadeOut):  # an author's class named Create: FadeOut by identity
    pass


class G1NegAuthorCreate(Scene):  # manim_class FadeOut (placed)
    def construct(self):
        s = Square()
        s.always.set_opacity(0.8)
        self.add(s)
        self.play(AuthorCreate(s), run_time=0.5)


class G2PosReversed(Scene):  # one frame, reversed: CE's first frame 0.8, the forced-0 stripped frame differs
    def construct(self):
        s = Square()
        s.always.set_opacity(0.8)
        self.add(s)
        self.play(FadeOut(s, run_time=1 / config.frame_rate, reverse_rate_function=True))


class G2PosStoppedSuccession(Scene):  # a stopped Succession under rate p/2, a follower among its members
    def construct(self):
        b, d, a = Dot(LEFT), Dot(RIGHT), Square()
        a.always.next_to(b, UP)
        self.add(b, d, a)
        self.play(Succession(b.animate.shift(UP), d.animate.shift(UP), a.animate.set_fill(RED, opacity=1)),
                  rate_func=lambda p: p / 2, run_time=1 / config.frame_rate)


class G2NegDefault(Scene):  # the same one-frame FadeOut with its default rate (I3's shape instead)
    def construct(self):
        s = Square()
        s.always.set_opacity(0.8)
        self.add(s)
        self.play(FadeOut(s, run_time=1 / config.frame_rate))


class ConstLiveFill(Scene):  # a .always with a constant colour and a following opacity, recoloured under a suspension
    def construct(self):
        t = ValueTracker(0.6)
        s = Square()
        s.always.set_fill(color=RED, opacity=t.get_value())
        self.add(s)
        s.suspend_updating()
        self.play(s.animate.set_fill(BLUE), run_time=0.5)
        s.resume_updating()
        self.wait(0.1)


class ConstIndicateBack(Scene):  # Indicate's there-and-back ends on the constant colour: the resume moves nothing
    def construct(self):
        s = Square()
        s.always.set_color(WHITE)
        self.add(s)
        self.play(Indicate(s), run_time=0.5)
        self.wait(0.1)


class StopOverwritten(Scene):  # a cleared .always whose every output a later call writes: overwritten
    def construct(self):
        t = ValueTracker(0.2)
        s = Square()
        s.always.set_opacity(t.get_value())
        self.add(s)
        self.wait(0.1)
        s.clear_updaters()
        s.always.set_opacity(0.5)
        self.play(t.animate.set_value(0.9), run_time=0.3)


class StopOtherProperty(Scene):  # cleared, then a follow of another property: the old output is left stopped
    def construct(self):
        t = ValueTracker(0.2)
        d = Dot()
        s = Square()
        s.always.set_opacity(t.get_value())
        self.add(s, d)
        self.wait(0.1)
        s.clear_updaters()
        s.always.next_to(d, RIGHT)
        self.play(t.animate.set_value(0.9), run_time=0.3)


class StopSuspended(Scene):  # suspend_updating on the handle while its input moves and it stays drawn
    def construct(self):
        d = Dot()
        s = Square()
        s.always.next_to(d, RIGHT)
        self.add(s, d)
        s.suspend_updating()
        self.play(d.animate.shift(UP), run_time=0.3)


class Quiet(FadeIn):  # an author's subclass of FadeIn that changes nothing
    pass


class FactAuthorQuiet(Scene):  # defined_in author, nearest library class FadeIn, no argument differs
    def construct(self):
        s = Square()
        s.always.set_opacity(0.8)
        self.play(Quiet(s), run_time=0.5)


class FactShiftOverTranslation(Scene):  # FadeIn(shift=UP) over a carrier whose updater writes translation: overlap
    def construct(self):
        d = Dot(RIGHT)
        s = Square()
        s.add_updater(lambda m: m.move_to(d))
        self.add(d)
        self.play(FadeIn(s, shift=UP), run_time=0.5)
