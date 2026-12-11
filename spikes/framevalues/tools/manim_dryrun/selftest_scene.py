"""A synthetic scene exercising each change class, to check dryrun.py's labels by eye."""
from manim import *


class SelfTest(Scene):
    def construct(self):
        c = Circle()
        self.play(Create(c), run_time=0.5)                      # count (trim)
        self.play(c.animate.shift(RIGHT), run_time=0.5)         # translate
        self.play(Rotate(c, PI / 3), run_time=0.5)              # similarity
        self.play(c.animate.stretch(2, 0), run_time=0.5)        # affine
        self.play(c.animate.set_color(RED), run_time=0.5)       # style
        s = Square()
        self.play(Transform(c, s), run_time=0.5)                # nonaffine (+count at alignment)
        self.wait(0.5)                                          # static (frozen)
        t = ValueTracker(0)
        n = always_redraw(lambda: DecimalNumber(t.get_value()).to_edge(UP))
        self.add(n)
        self.play(t.animate.set_value(10), run_time=0.5)        # updater:always_redraw
        self.play(FadeOut(c), run_time=0.5)                     # style
        self.wait(0.5)                                          # live wait (updater present)
        txt = Text("ab")
        self.play(Write(txt), run_time=0.5)                     # Text cache path
