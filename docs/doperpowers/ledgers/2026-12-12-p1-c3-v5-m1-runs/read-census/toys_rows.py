from manim import *


class T2(Scene):  # copies read own (row 2) and later (row 2)
    def construct(self):
        A, B = Dot(2 * LEFT), Dot(2 * RIGHT)
        self.add(A, B)
        A.add_updater(lambda m: (A.get_x(), B.get_y()))
        self.play(A.animate.shift(RIGHT), B.animate.shift(UP), run_time=0.2)


class T3(Scene):  # F reading later before its finish (row 2), A after-loop (row 3)
    def construct(self):
        A, B = Dot(2 * LEFT), Dot(2 * RIGHT)
        self.add(A, B)
        A.add_updater(lambda m: B.get_y())
        self.play(A.animate.shift(RIGHT), B.animate.shift(UP), run_time=0.25)


class T5(Scene):  # body set: before (row 3 / 5b?), after (7), wait entry (7), N
    def construct(self):
        sq, o = Square(), Dot(3 * DOWN)
        self.add(sq, o)
        o.add_updater(lambda m, dt: sq.get_x())
        self.play(sq.animate.shift(UP), run_time=0.1)
        sq.move_to(2 * RIGHT)
        self.wait(0.1)
        self.play(sq.animate.shift(DOWN), run_time=0.1)


class T6a(Scene):  # rule 2
    def construct(self):
        A, r, w = Dot(2 * LEFT), Dot(3 * DOWN), Dot(3 * DOWN + RIGHT)
        self.add(A, r, w)
        r.add_updater(lambda m: A.get_x())
        w.add_updater(lambda m: A.set_x(A.get_x() + 0.5))
        self.play(A.animate.shift(RIGHT), run_time=0.1)


class T6b(Scene):  # rule 4
    def construct(self):
        P, C, o = Square(2.0), Square(1.0), Dot(3 * UP)
        P.add(C)
        for m in (P, C):
            m.add_updater(lambda m, dt: m.shift(RIGHT * (1 / 64 + dt)))
        self.add(P, o)
        o.add_updater(lambda m: P.get_x())
        self.play(P.animate(suspend_mobject_updating=False).shift(RIGHT), run_time=0.1)


class T7(Scene):  # FadeOut finish (rule 3) and clean-up restore (row 4)
    def construct(self):
        s, o = Square(fill_opacity=1), Dot(3 * DOWN)
        self.add(s, o)
        o.add_updater(lambda m: s.get_fill_opacity())
        self.play(FadeOut(s), run_time=0.1)
        self.wait(0.1)


class T8(Scene):  # FadeIn of sq2 after a wait: 5b before, 5 at N
    def construct(self):
        sq2, o = Square(fill_opacity=1), Dot(3 * DOWN)
        self.add(sq2, o)
        o.add_updater(lambda m, dt: sq2.get_fill_opacity())
        self.wait(0.1)
        self.play(FadeIn(sq2), run_time=0.1)


class T9(Scene):  # copies of an earlier item read (row 1, earlier), body call B
    def construct(self):
        A, B = Dot(2 * LEFT), Dot(2 * RIGHT)
        self.add(A, B)
        B.add_updater(lambda m: A.get_x())
        self.play(A.animate.shift(RIGHT), B.animate.shift(UP), run_time=0.2)
        B.suspend_updating()
        A.shift(DOWN)
        B.resume_updating()


class T10(Scene):  # a scene updater reading an animated object (O row 1), and a timed wait's reads before a begin
    def construct(self):
        A = Dot(2 * LEFT)
        self.add(A)
        self.add_updater(lambda dt: A.get_x())
        self.play(A.animate.shift(RIGHT), run_time=0.1)
        self.wait(0.1)
        self.play(FadeOut(A), run_time=0.1)
