"""Dry scenes for M1b's mirror (M1 for V10 and V5, C3, 2026-12-17): mirror-spec.md §6's positives and negatives as CE
cases, plus the narrowing, the FadeOut-scale line, the shift subjects, the served entries' subjects and CE's other
Transform subclasses. Every scene carries one updater (a dot `d` that follows `a`, or reads what its comment says),
so each is a baked-route stand-in; each comment gives the expected (M)/(R) facts and the §4 CE term."""
from manim import *  # noqa: F403


def follower(scene, target, how="center"):
    d = Dot()
    if how == "center":
        d.add_updater(lambda m: m.move_to(target.get_center() + DOWN))
    elif how == "len":
        d.add_updater(lambda m: m.set_x(len(target) * 0.1))
    elif how == "iter":
        d.add_updater(lambda m: m.set_x(sum(1 for _ in target) * 0.1))
    elif how == "opacity":
        d.add_updater(lambda m: m.set_opacity(target.get_fill_opacity()))
    elif how == "tracker":
        d.add_updater(lambda m: m.set_x(target.get_value()))
    scene.add(d)
    return d


class MPosReplacementOpacity(Scene):  # (M) ReplacementTransform, paint read of a: main refuses the read (not comparable)
    def construct(self):
        a, b = Square(fill_opacity=0.5), Circle().shift(RIGHT)
        self.add(a)
        follower(self, a, "opacity")
        self.play(ReplacementTransform(a, b))


class MPosTransformLen(Scene):  # (M) Transform of a 2-member group into 3: align adds members, len read differs: wrong
    def construct(self):
        src = VGroup(Square(), Square().shift(RIGHT))
        tgt = VGroup(Circle(), Circle().shift(RIGHT), Circle().shift(2 * RIGHT))
        self.add(src)
        follower(self, src, "len")
        self.play(Transform(src, tgt))
        self.wait(0.2)


class MPosTransformIter(Scene):  # (M) the same with iteration: wrong
    def construct(self):
        src = VGroup(Square(), Square().shift(RIGHT))
        tgt = VGroup(Circle(), Circle().shift(RIGHT), Circle().shift(2 * RIGHT))
        self.add(src)
        follower(self, src, "iter")
        self.play(Transform(src, tgt))


class MPosTransformFromCopy(Scene):  # (M) TransformFromCopy(a, b): CE morphs b in place; a read of a: a as authored: right
    def construct(self):
        a, b = Square(), Circle().shift(RIGHT)
        self.add(a)
        follower(self, a, "center")
        self.play(TransformFromCopy(a, b))


class MPosGroupBesideFadeOut(Scene):  # (M) a Transform inside an AnimationGroup beside a FadeOut: first hit path [0, 0]
    def construct(self):
        a, b, c = Square(), Circle().shift(RIGHT), Triangle().shift(LEFT)
        self.add(a, c)
        follower(self, c, "center")
        self.play(AnimationGroup(Transform(a, b), FadeOut(c)))


class MPosTMSLen(Scene):  # (M) TransformMatchingShapes with len(src): the source's length stays: right (tms_length)
    def construct(self):
        src = VGroup(Square(), Circle().shift(RIGHT))
        tgt = VGroup(Circle().shift(LEFT), Square().shift(2 * RIGHT))
        self.add(src)
        follower(self, src, "len")
        self.play(TransformMatchingShapes(src, tgt))


class MPosUnrelatedTracker(Scene):  # (M) Transform; the updater reads an unrelated tracker only: right
    def construct(self):
        a, b = Square(), Circle()
        t = ValueTracker(0.5)
        self.add(a)
        follower(self, t, "tracker")
        self.play(Transform(a, b))


class RPosUncreate(Scene):  # (R) Uncreate (not FadeOut); a read of a's centre after it
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(Uncreate(a))
        self.wait(0.2)


class RPosFadeOutShift(Scene):  # (R) FadeOut(a, shift=RIGHT): departure shift; a's centre read after it
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, shift=RIGHT))
        self.wait(0.2)


class RPosFadeInRemover(Scene):  # (R) FadeIn(a, remover=True): class and flags depart
    def construct(self):
        a = Square()
        follower(self, a, "center")
        self.play(FadeIn(a, remover=True))


class MyFadeOut(FadeOut):
    pass


class RPosFadeOutSubclass(Scene):  # (R) a scene's subclass of FadeOut: departure class
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(MyFadeOut(a))


class NegFadeOutLinear(Scene):  # listed removal: FadeOut at linear; no hit
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, rate_func=linear))


class NegFadeOutDefault(Scene):  # listed removal: FadeOut at its default (smooth); no hit
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a))


class NegNoMorph(Scene):  # no hit: Add, FadeIn and .animate only
    def construct(self):
        a, b = Square(), Circle()
        follower(self, a, "center")
        self.play(Add(a), FadeIn(b))
        self.play(Indicate(b))
        self.play(a.animate.shift(RIGHT))


class WNarrowLag(Scene):  # narrowing: FadeOut of a group with lag_ratio 0.5 (listed before, not now)
    def construct(self):
        a = VGroup(Square(), Circle().shift(RIGHT))
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, lag_ratio=0.5))


class WNarrowRate(Scene):  # narrowing: FadeOut at there_and_back
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, rate_func=there_and_back))


class WNarrowNoSuspend(Scene):  # narrowing: FadeOut with suspend_mobject_updating=False
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, suspend_mobject_updating=False))


class WNarrowReverse(Scene):  # narrowing: FadeOut with reverse_rate_function=True
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, reverse_rate_function=True))


class SFadeOutScale(Scene):  # (R) FadeOut(a, scale=0.5): scale its only departure (the FadeOut-scale line)
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, scale=0.5))
        self.wait(0.2)


class SFadeOutShiftZero(Scene):  # (R) FadeOut(a, shift=ORIGIN): a zero vector passed is not None: departure shift
    def construct(self):
        a = Square()
        self.add(a)
        follower(self, a, "center")
        self.play(FadeOut(a, shift=ORIGIN))


class MyDot(Dot):
    pass


class ShSubjects(Scene):  # .animate.shift subjects: Dot (exact), ValueTracker, Square, a scene's Dot subclass
    def construct(self):
        p, t, s, q = Dot(), ValueTracker(0), Square(), MyDot()
        self.add(p, s, q)
        follower(self, p, "center")
        self.play(p.animate.shift(RIGHT))
        self.play(t.animate.shift(RIGHT))
        self.play(s.animate.shift(RIGHT))
        self.play(q.animate.shift(RIGHT))
        self.play(p.animate.shift(np.array([1, 0, 0])).set_fill(RED))


class EServedSubjects(Scene):  # the served entries' subjects: set_value, set_fill(opacity), Add, FadeIn of a group
    def construct(self):
        t, a = ValueTracker(0), Square()
        g = VGroup(Circle(), Text("x"))
        follower(self, t, "tracker")
        self.play(Add(a), Indicate(t))
        self.play(t.animate.set_value(2))
        self.play(a.animate.set_fill(opacity=0.5), rate_func=linear)
        self.play(FadeIn(g))
        self.play(FadeOut(g))


class OOtherTransforms(Scene):  # CE's other Transform subclasses, not morphs; ShrinkToCenter's remover flag as CE has it
    def construct(self):
        a, b = Square(), Circle()
        self.add(a, b)
        follower(self, a, "center")
        self.play(FadeToColor(a, RED))
        self.play(ScaleInPlace(a, 1.5))
        self.play(ApplyMethod(a.shift, UP))
        a.generate_target()
        a.target.shift(DOWN)
        self.play(MoveToTarget(a))
        self.play(ShrinkToCenter(b))
