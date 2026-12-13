from manim import *


class H1(Scene):  # always_redraw: become on its receiver; next_to own-receiver; a direct read; DecimalNumber set_value
    def construct(self):
        A = Dot(LEFT)
        lab = always_redraw(lambda: Text("a", font_size=20).next_to(A, UP))
        d = DecimalNumber(0)
        d.add_updater(lambda m: m.set_value(A.get_x()))
        o = Dot(3 * DOWN)
        o.add_updater(lambda m: m.move_to(A).shift(DOWN))
        self.add(A, lab, d, o)
        self.play(A.animate.shift(RIGHT), run_time=0.2)
        self.play(A.animate.shift(LEFT), run_time=0.1)


class H2(Scene):  # two animations of one play on one aspect of one object
    def construct(self):
        A, o = Dot(LEFT), Dot(3 * DOWN)
        o.add_updater(lambda m: A.get_x())
        self.add(A, o)
        self.play(A.animate.shift(RIGHT), Rotate(A, 1.0, about_point=ORIGIN), run_time=0.2)
