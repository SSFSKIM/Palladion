from manim import *


class N1(Scene):  # row 1 at N: a scene updater reads each clip's object on the play's first frame (.animate, Create,
    def construct(self):  # Indicate), a second play so N is not the scene's first frame
        a, b, c = Square().shift(LEFT * 3), Circle(), Triangle().shift(RIGHT * 3)
        o = Dot(DOWN * 3)
        o.add_updater(lambda m: m.set_opacity(0.5 + 0.0 * (a.get_x() + b.get_fill_opacity() + c.get_y())))
        self.add(o, a, c)
        self.play(Indicate(o), run_time=0.2)
        self.play(a.animate.shift(UP), run_time=0.2)
        self.play(Create(b), run_time=0.2)
        self.play(Indicate(c), run_time=0.2)


class N2(Scene):  # as N1, the circle read by its points (Create writes points, not fill)
    def construct(self):
        a, b, c = Square().shift(LEFT * 3), Circle(), Triangle().shift(RIGHT * 3)
        o = Dot(DOWN * 3)
        o.add_updater(lambda m: m.set_opacity(0.5 + 0.0 * (a.get_x() + b.get_x() + c.get_y())))
        self.add(o, a, c)
        self.play(Indicate(o), run_time=0.2)
        self.play(a.animate.shift(UP), run_time=0.2)
        self.play(Create(b), run_time=0.2)
        self.play(Indicate(c), run_time=0.2)
