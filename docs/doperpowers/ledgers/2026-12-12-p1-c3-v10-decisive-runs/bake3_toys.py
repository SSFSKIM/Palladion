from manim import *

T = ValueTracker(0)


class P1MoveTo(Scene):  # outright move_to after an animation on the dot: x, y, z overwrite; the rest carry
    def construct(self):
        d = Square(0.5)
        self.add(d)
        self.play(d.animate.shift(RIGHT), run_time=0.3)
        t = ValueTracker(0)
        d.add_updater(lambda m, dt: m.move_to([t.get_value(), 1, 0]))
        self.play(t.animate.set_value(2), run_time=0.3)


class P2Shift(Scene):  # relative shift, suspended through the animation, probed at the boundary call
    def construct(self):
        d = Square(0.5)
        d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
        self.add(d)
        self.wait(0.2)
        self.play(d.animate.shift(UP), run_time=0.3)
        self.wait(0.2)


class P3SetX(Scene):  # set_x: x overwrite, y and z carry
    def construct(self):
        d = Square(0.5)
        self.add(d)
        self.play(d.animate.shift(UP), run_time=0.3)
        t = ValueTracker(0)
        d.add_updater(lambda m: m.set_x(t.get_value()))
        self.play(t.animate.set_value(2), run_time=0.3)


class P4SetColor(Scene):  # outright set_color: fill and stroke colour overwrite
    def construct(self):
        d = Square(0.5, fill_opacity=0.5)
        self.add(d)
        self.play(d.animate.set_color(BLUE), run_time=0.3)
        d.add_updater(lambda m, dt: m.set_color(RED))
        self.wait(0.3)


class P5Rotate(Scene):  # rotate(w dt): angle carry
    def construct(self):
        d = Square(0.5)
        self.add(d)
        self.play(d.animate.shift(UP), run_time=0.3)
        d.add_updater(lambda m, dt: m.rotate(2 * dt))
        self.wait(0.3)


class B1BoxSelf(Scene):  # reads the centre of a dot it moves: first set {dot}, the others empty
    def construct(self):
        d = Dot()

        def step(m, dt):
            c = m.get_center()
            m.move_to(c + RIGHT * dt)
        d.add_updater(step)
        self.add(d)
        self.wait(0.3)


class B2BoxParent(Scene):  # the same with its parent group under .animate.shift: third set {group}
    def construct(self):
        d = Dot()
        g = VGroup(d, Square(0.3).shift(LEFT))

        def step(m, dt):
            c = m.get_center()
            m.move_to(c + RIGHT * dt)
        d.add_updater(step)
        self.add(g)
        self.wait(0.1)
        self.play(g.animate(suspend_mobject_updating=False).shift(UP), run_time=0.3)


class V1Verbs(Scene):  # verbs through a helper, a points assignment, a setattr; follows_bake and family change
    def construct(self):
        a, b, c = Dot(), Dot().shift(UP), Dot().shift(DOWN)
        grp = VGroup()

        def helper(m, v):
            m.move_to(v)

        def wa(m, dt):  # W: writes b, reads a
            b.set_x(a.get_x())

        def ua(m, dt):  # U: reads b, writes c (helper), assigns a's points directly
            helper(c, b.get_center() + DOWN)
            a.points[:, 0] += dt
            m.stroke_width = 2

        def grow(m, dt):  # family change: adds a new dot each call
            m.add(Dot(radius=0.02).shift(RIGHT * len(m.submobjects) * 0.05))
        a.add_updater(wa)
        a.add_updater(ua)
        grp.add_updater(grow)
        self.add(a, b, c, grp)
        self.wait(0.2)


class W1During(Scene):  # the step writes the dot while an animation changes its colour: within, writes_during > 0
    def construct(self):
        d = Dot()
        d.add_updater(lambda m, dt: m.shift(RIGHT * dt))
        self.add(d)
        self.play(d.animate(suspend_mobject_updating=False).set_color(RED), run_time=0.3)
        self.wait(0.1)


class R1RateShape(Scene):  # a short leaf with an unclamped rate, then a later member on the same dot after a gap
    def construct(self):
        d = Dot()
        self.add(d)
        self.play(AnimationGroup(d.animate(rate_func=lambda t: t).shift(RIGHT),
                                 Wait(0.2), d.animate.set_color(RED), lag_ratio=1.0), run_time=1)
        self.play(d.animate(rate_func=lambda t: t, run_time=0.3).shift(UP), FadeIn(Square(), run_time=1))


class T1TransformReads(Scene):  # a step reads a ReplacementTransform's source during the play and after it
    def construct(self):
        a, b = Square(), Circle().shift(RIGHT)
        tr = ValueTracker(0)
        tr.add_updater(lambda m, dt: m.set_value(a.get_center()[0] + dt))
        self.add(a, tr)
        self.play(ReplacementTransform(a, b), run_time=0.3)
        self.wait(0.2)
