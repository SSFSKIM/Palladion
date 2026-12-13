from manim import *


class Lb(Scene):  # line b: interior, copies' updater translates (set_y), P translates, copies disagree, reader not stateful
    def construct(self):
        T = ValueTracker(0)
        X, o = Dot(LEFT), Dot(3 * DOWN)
        X.add_updater(lambda m: m.set_y(T.get_value()))
        o.add_updater(lambda m: X.get_x())
        self.add(X, o, T)
        self.play(X.animate.shift(RIGHT), T.animate.set_value(1), run_time=0.2)


class Ld(Scene):  # line d: the same, reader takes dt
    def construct(self):
        T = ValueTracker(0)
        X, o = Dot(LEFT), Dot(3 * DOWN)
        X.add_updater(lambda m: m.set_y(T.get_value()))
        o.add_updater(lambda m, dt: X.get_x())
        self.add(X, o, T)
        self.play(X.animate.shift(RIGHT), T.animate.set_value(1), run_time=0.2)


class Le(Scene):  # line e: P rotates (another kind)
    def construct(self):
        T = ValueTracker(0)
        X, o = Square(), Dot(3 * DOWN)
        X.add_updater(lambda m: m.set_y(T.get_value()))
        o.add_updater(lambda m: X.get_x())
        self.add(X, o, T)
        self.play(Rotate(X, 1.0), T.animate.set_value(1), run_time=0.2)


class La(Scene):  # line a: the reader reads opacity, which the copies' updater does not change
    def construct(self):
        T = ValueTracker(0)
        X, o = Square(fill_opacity=1), Dot(3 * DOWN)
        X.add_updater(lambda m: m.set_y(T.get_value()))
        o.add_updater(lambda m: X.get_fill_opacity())
        self.add(X, o, T)
        self.play(X.animate.shift(RIGHT), T.animate.set_value(1), run_time=0.2)


class Lf(Scene):  # line f: opacity changed by both the copies' updater and P (kind undecided)
    def construct(self):
        T = ValueTracker(0.5)
        X, o = Square(fill_opacity=1), Dot(3 * DOWN)
        X.add_updater(lambda m: m.set_fill(opacity=T.get_value()))
        o.add_updater(lambda m: X.get_fill_opacity())
        self.add(X, o, T)
        self.play(X.animate.set_fill(opacity=0.2), T.animate.set_value(1), run_time=0.2)


class Lg(Scene):  # a lagged group: the first member's interval ends while the group runs
    def construct(self):
        A, B, o = Dot(LEFT), Dot(RIGHT), Dot(3 * DOWN)
        o.add_updater(lambda m: (A.get_x(), B.get_x()))
        self.add(A, B, o)
        self.play(LaggedStart(A.animate.shift(UP), B.animate.shift(UP), lag_ratio=1.0), run_time=0.4)


class Ls(Scene):  # a Succession
    def construct(self):
        A, B, o = Dot(LEFT), Dot(RIGHT), Dot(3 * DOWN)
        o.add_updater(lambda m: (A.get_x(), B.get_x()))
        self.add(A, B, o)
        self.play(Succession(A.animate.shift(UP), B.animate.shift(UP)), run_time=0.4)
