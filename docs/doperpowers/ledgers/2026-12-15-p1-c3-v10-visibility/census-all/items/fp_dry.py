"""Dry-test scenes for admit-fp.py (M1, 2026-12-17). No TeX. Not a record."""
from manim import *  # noqa: F403


class Follow(Scene):  # a redraw that only moves: one translation-frame entry, many raw
    def construct(self):
        x = ValueTracker(0)
        c = always_redraw(lambda: Circle(radius=0.5).move_to([x.get_value(), 0, 0]))
        self.add(c)
        self.play(x.animate.set_value(3), run_time=1)


class Turn(Scene):  # a redraw that turns: many translation entries, one similarity entry
    def construct(self):
        a = ValueTracker(0)
        s = always_redraw(lambda: Square().rotate(a.get_value()))
        self.add(s)
        self.play(a.animate.set_value(1), run_time=1)


class Label(Scene):  # a Text label redrawn with a changing string: structure changes when the glyph count does
    def construct(self):
        t = ValueTracker(0)
        lab = always_redraw(lambda: Text(f"{t.get_value():.1f}").to_edge(UP))
        self.add(lab)
        self.play(t.animate.set_value(12), run_time=1)


class Grow(Scene):  # a Dot, then two dots: grows once; members carry the updater after
    def construct(self):
        c = ValueTracker(0)
        r = always_redraw(lambda: Dot() if c.get_value() < 0.5 else VGroup(Dot(LEFT), Dot(RIGHT)))
        self.add(r)
        self.play(c.animate.set_value(1), run_time=0.5)


class AuthorBecome(Scene):  # an author's become-in-updater site
    def construct(self):
        x = ValueTracker(0)
        d = Dot()
        d.add_updater(lambda m: m.become(Dot([x.get_value(), 1, 0])))
        self.add(d)
        self.play(x.animate.set_value(2), run_time=0.5)


class CreationRead(Scene):  # a tracker read as a number inside always_redraw's first call, the tracker animated after
    def construct(self):
        x = ValueTracker(1)
        r = always_redraw(lambda: Circle(radius=0.3 + 0.1 * round(x.get_value())))
        self.add(r)
        self.play(x.animate.set_value(3), run_time=0.5)


class GroupMove(Scene):  # a redrawn group whose tree and point counts stay: (b) at every call, checked
    def construct(self):
        x = ValueTracker(0)
        g = always_redraw(lambda: VGroup(Circle(radius=0.3).move_to([x.get_value(), 0, 0]),
                                         Square(side_length=0.4).move_to([x.get_value(), 1, 0])))
        self.add(g)
        self.play(x.animate.set_value(2), run_time=0.5)


class MatchFlag(Scene):  # become with match_center: no plain copy, counted unchecked
    def construct(self):
        x = ValueTracker(0)
        d = Dot()
        d.add_updater(lambda m: m.become(Square(side_length=0.2 + 0.1 * x.get_value()), match_center=True))
        self.add(d)
        self.play(x.animate.set_value(2), run_time=0.3)


class Alias(Scene):  # become whose output holds a receiver member: the loop writes a, then reads it
    def construct(self):
        x = ValueTracker(0)
        a, b = Dot(LEFT), Dot(RIGHT)
        r = VGroup(a, b)
        r.add_updater(lambda m: m.become(VGroup(Dot([x.get_value(), 1, 0]), a)))
        self.add(r)
        self.play(x.animate.set_value(1), run_time=0.2)


class ZAfter(Scene):  # a z_index set after always_redraw must survive each become
    def construct(self):
        x = ValueTracker(0)
        c = always_redraw(lambda: Circle(radius=0.3).move_to([x.get_value(), 0, 0]))
        c.set_z_index(5)
        self.add(c)
        self.play(x.animate.set_value(1), run_time=0.3)
