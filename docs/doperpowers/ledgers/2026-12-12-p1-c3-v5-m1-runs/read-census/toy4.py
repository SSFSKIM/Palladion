from manim import *


class R1(Scene):  # (a) a Line between two moving dots; (b) a DecimalNumber of a tracker; (a-text) a fixed Text placed
    def construct(self):
        t = ValueTracker(0)
        A, B = Dot(LEFT), Dot(RIGHT)
        line = always_redraw(lambda: Line(A.get_center(), B.get_center()))
        num = always_redraw(lambda: DecimalNumber(t.get_value()).to_corner(UL))
        lab = always_redraw(lambda: Text("A").next_to(A, UP))
        self.add(A, B, line, num, lab)
        self.play(A.animate.shift(UP), t.animate.set_value(3), run_time=0.5)


class R2(Scene):  # (c) members change; (c) style changes; an author's become; read by another updater; animated by a play
    def construct(self):
        t = ValueTracker(1)
        dots = always_redraw(lambda: VGroup(*[Dot(RIGHT * i) for i in range(int(t.get_value()))]))
        col = always_redraw(lambda: Square().set_color(interpolate_color(RED, BLUE, t.get_value() / 4)))
        sq = Square()
        sq.add_updater(lambda m: m.become(Circle(radius=t.get_value() / 4)))
        follower = Dot(DOWN * 2)
        follower.add_updater(lambda m: m.set_x(col.get_center()[0]))
        self.add(dots, col, sq, follower)
        self.play(t.animate.set_value(4), run_time=0.5)
        self.play(FadeOut(col), run_time=0.2)


class R3(Scene):  # copies: a redrawn Line under FadeOut (the copy's updater runs too) and an author's become under
    # Indicate; the shown-only measures should see one output per frame, the all-calls count more
    def construct(self):
        t = ValueTracker(0)
        line = always_redraw(lambda: Line(LEFT, RIGHT + UP * t.get_value()))
        sq = Square()
        sq.add_updater(lambda m: m.become(Square(side_length=1 + t.get_value())))
        self.add(line, sq)
        self.play(t.animate.set_value(1), run_time=0.5)
        self.play(t.animate.set_value(2), Indicate(sq), FadeOut(line), run_time=0.5)


def _grow(t):
    return lambda m: m.become(Square(side_length=0.5 + t.get_value()).move_to(m.get_center()))


class R4(Scene):  # one site, several instances: a helper updater on three squares, an always_redraw in a loop of
    # three Dots; per instance: members and style constant, form (a); outputs and anchors summed over instances
    def construct(self):
        t = ValueTracker(0)
        sqs = [Square().shift(RIGHT * i) for i in range(3)]
        for s in sqs:
            s.add_updater(_grow(t))
        dots = [always_redraw(lambda i=i: Dot(UP * t.get_value() + LEFT * i)) for i in range(3)]
        self.add(*sqs, *dots)
        self.play(t.animate.set_value(1), run_time=0.5)
