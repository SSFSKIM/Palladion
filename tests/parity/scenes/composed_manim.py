"""The composed parity set as Manim scenes (C3 composite, "Parity registration").

Each class is one registered scene, written for Manim CE 0.20.1 at 30 fps, 1920 x 1080,
on Manim's black background. `registry.py` says which rows of the coverage table a scene
exercises, which frames are registered and what is read at each; the Palladion script of
the same content is `composed_palladion.py`, written as its vocabulary reaches trunk.

Every scene is composed from rows of the coverage table. Measured shapes wear the three
primaries or white and nothing else lights those channels (`tests/parity/measure.py`);
shapes of different colours never touch, so no pixel mixes two inks. Run times are ones
for which the pinned release plays exactly run_time x 30 frames, except in the scenes of
Manim's frame clock; the generator (`tests/parity/generators/v10_composed.py`) asserts
each scene's frame count.

Never imported by a test: the generator runs it under the pinned release, offline.
"""
import numpy as np
from manim import *  # noqa: F401,F403

R, G, B = PURE_RED, PURE_GREEN, PURE_BLUE
SOLID = {"fill_opacity": 1, "stroke_width": 0}


# ---------------------------------------------------------------------------- placement
class MoveToAndShift(Scene):
    def construct(self):
        a = Square(side_length=1.2, color=R, **SOLID).move_to([-4.5, 2.25, 0])
        b = Circle(radius=0.8, color=G, **SOLID).move_to(3 * RIGHT + 1.5 * DOWN).shift(0.75 * UP + 0.4 * LEFT)
        c = Rectangle(width=2.4, height=0.6, color=B, **SOLID).set_x(1.3).set_y(-2.9)
        self.add(a, b, c)
        self.wait(0.5)


class MoveToAlignedEdge(Scene):
    def construct(self):
        a = Rectangle(width=3.0, height=1.0, color=R, **SOLID).move_to([-6, 3, 0], aligned_edge=UL)
        b = Square(side_length=1.5, color=G, **SOLID).move_to(ORIGIN, aligned_edge=DOWN)
        c = Circle(radius=0.6, color=B, **SOLID).move_to(b.get_corner(DR) + [2.0, -0.5, 0], aligned_edge=LEFT)
        self.add(a, b, c)
        self.wait(0.5)


class NextTo(Scene):
    def construct(self):
        base = Rectangle(width=3.0, height=1.5, color=R, **SOLID).move_to([-1.0, 0.5, 0])
        right = Square(side_length=0.8, color=G, **SOLID).next_to(base, RIGHT)
        below = Circle(radius=0.5, color=B, **SOLID).next_to(base, DOWN, buff=0.6, aligned_edge=LEFT)
        self.add(base, right, below)
        self.wait(0.5)


class NextToDiagonalAndPoint(Scene):
    def construct(self):
        base = Circle(radius=1.1, color=R, **SOLID).move_to([0.5, -0.75, 0])
        corner = Rectangle(width=1.6, height=0.7, color=G, **SOLID).next_to(base, UR, buff=0.1)
        at_point = Square(side_length=1.0, color=B, **SOLID).next_to([-3.0, 1.5, 0], LEFT, buff=0.5)
        self.add(base, corner, at_point)
        self.wait(0.5)


class Arrange(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID)
        b = Rectangle(width=2.2, height=1.8, color=G, **SOLID)
        c = Circle(radius=0.4, color=B, **SOLID)
        VGroup(a, b, c).arrange(RIGHT, buff=0.4)
        self.add(a, b, c)
        self.wait(0.5)


class ArrangeDownAligned(Scene):
    def construct(self):
        a = Rectangle(width=3.0, height=0.5, color=R, **SOLID)
        b = Rectangle(width=1.2, height=1.1, color=G, **SOLID)
        c = Rectangle(width=2.0, height=0.8, color=B, **SOLID)
        VGroup(a, b, c).arrange(DOWN, aligned_edge=LEFT, buff=0.2).to_corner(UL, buff=0.75)
        self.add(a, b, c)
        self.wait(0.5)


class AlignTo(Scene):
    def construct(self):
        base = Rectangle(width=2.0, height=3.0, color=R, **SOLID).move_to([-2.5, 0.25, 0])
        top = Square(side_length=1.0, color=G, **SOLID).move_to([1.0, -2.0, 0]).align_to(base, UP)
        left = Circle(radius=0.7, color=B, **SOLID).move_to([3.5, -1.5, 0]).align_to([4.0, 0, 0], LEFT)
        self.add(base, top, left)
        self.wait(0.5)


class ToEdgeAndCorner(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID).to_edge(LEFT)
        b = Rectangle(width=1.8, height=0.9, color=G, **SOLID).to_corner(UR, buff=0.3)
        c = Circle(radius=0.6, color=B, **SOLID).shift(2 * RIGHT).to_edge(DOWN, buff=1.0)
        self.add(a, b, c)
        self.wait(0.5)


class ScaleAndStretch(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID).move_to([-4.5, 1.5, 0]).scale(1.5)
        a.scale(0.5, about_edge=LEFT)
        b = Rectangle(width=1.0, height=0.5, color=G, **SOLID).move_to([1.0, 1.0, 0]).scale(2, about_point=ORIGIN)
        c = Square(side_length=1.0, color=B, **SOLID).move_to([-1.0, -2.0, 0]).stretch(2.5, 0)
        c.stretch_to_fit_height(0.4)
        self.add(a, b, c)
        self.wait(0.5)


class FitAndRotate(Scene):
    def construct(self):
        a = Rectangle(width=1.0, height=0.25, color=R, **SOLID).scale_to_fit_width(3.0).move_to([-3.5, 2.0, 0])
        b = Square(side_length=1.4, color=G, **SOLID).move_to([2.0, 1.0, 0]).rotate(PI / 6)
        c = Rectangle(width=2.0, height=0.5, color=B, **SOLID).move_to([2.0, -1.0, 0])
        c.rotate(PI / 2, about_point=[0, -1.0, 0])
        self.add(a, b, c)
        self.wait(0.5)


class ArrangeInGridAndMatch(Scene):
    def construct(self):
        # Colours go by column, so each colour's ink is one column of the grid.
        cells = VGroup(*[
            Rectangle(width=w, height=0.6, color=col, **SOLID)
            for _ in range(2) for w, col in ((1.0, R), (1.6, G), (0.7, B))
        ])
        cells.arrange_in_grid(rows=2, cols=3, buff=(0.5, 0.3)).move_to([0, 1.5, 0])
        d = Square(side_length=0.5, color=R, **SOLID).move_to([0, -2.0, 0]).match_x(cells[0])
        e = Square(side_length=0.5, color=G, **SOLID).move_to([0, -2.0, 0]).match_width(cells[1]).match_x(cells[1])
        self.add(cells, d, e)
        self.wait(0.5)


class GroupsReduceDifferentPoints(Scene):
    def construct(self):
        # A filled cubic whose handles lie outside its anchors: a VGroup's box is of the
        # anchors, a Group's of every point, and next_to shows the difference.
        def bow(y):
            m = VMobject(color=R, **SOLID)
            m.points = np.array([[-3, y, 0], [-4.5, y + 2, 0], [0.5, y + 2, 0], [-1, y, 0]], dtype=float)
            return m

        upper, lower = bow(1.0), bow(-2.5)
        beside_anchors = Square(side_length=0.6, color=G, **SOLID).next_to(VGroup(upper), RIGHT, buff=0.5)
        beside_points = Square(side_length=0.6, color=B, **SOLID).next_to(Group(lower), RIGHT, buff=0.5)
        self.add(upper, lower, beside_anchors, beside_points)
        self.wait(0.5)


class GroupPlacement(Scene):
    def construct(self):
        a = Square(side_length=0.8, color=R, **SOLID)
        b = Circle(radius=0.5, color=R, **SOLID).next_to(a, RIGHT, buff=0.3)
        pair = VGroup(a, b).move_to([-3.0, 1.0, 0])
        c = Rectangle(width=1.0, height=2.0, color=G, **SOLID).next_to(pair, DOWN, buff=0.4)
        d = Square(side_length=1.0, color=B, **SOLID).move_to(pair.get_center() + 5 * RIGHT)
        self.add(pair, c, d)
        self.wait(0.5)


# ---------------------------------------------------------------------------- shapes
class LineDotRectangle(Scene):
    def construct(self):
        line = Line([-5.0, 2.0, 0], [-1.0, 3.0, 0], color=R)
        dot = Dot(point=[2.0, 1.0, 0], radius=0.3, color=G)
        rect = Rectangle(width=3.0, height=1.0, color=B).move_to([1.0, -2.0, 0])
        self.add(line, dot, rect)
        self.wait(0.5)


class CircleArrowDashedLine(Scene):
    def construct(self):
        circle = Circle(radius=1.25, color=R).move_to([-4.0, 0.5, 0])
        arrow = Arrow([-1.0, -2.0, 0], [2.0, 1.0, 0], color=G, buff=0)
        dashed = DashedLine([3.0, 3.0, 0], [6.0, -1.0, 0], color=B)
        self.add(circle, arrow, dashed)
        self.wait(0.5)


class SurroundingAndRounded(Scene):
    def construct(self):
        inner = Square(side_length=1.0, color=R, **SOLID).move_to([-3.0, 0.5, 0])
        around = SurroundingRectangle(inner, color=G, buff=0.2)
        rounded = RoundedRectangle(corner_radius=0.3, width=2.5, height=1.2, color=B, **SOLID).move_to([2.5, -1.0, 0])
        self.add(inner, around, rounded)
        self.wait(0.5)


class PolygonArcSquare(Scene):
    def construct(self):
        poly = Polygon([-6.0, -1.0, 0], [-3.5, -2.5, 0], [-2.5, 0.5, 0], [-4.5, 2.0, 0], color=R, **SOLID)
        arc = Arc(radius=1.5, start_angle=PI / 6, angle=PI / 2, color=G).move_arc_center_to([0.5, -1.0, 0])
        square = Square(side_length=1.6, color=B).move_to([4.0, 1.0, 0])
        self.add(poly, arc, square)
        self.wait(0.5)


class TriangleDoubleArrowEllipse(Scene):
    def construct(self):
        tri = Triangle(color=R, **SOLID).move_to([-4.0, 1.0, 0])
        double = DoubleArrow([-1.5, 2.5, 0], [2.5, 2.5, 0], color=G, buff=0)
        ellipse = Ellipse(width=3.0, height=1.2, color=B, **SOLID).move_to([2.0, -1.5, 0])
        self.add(tri, double, ellipse)
        self.wait(0.5)


# ---------------------------------------------------------------------------- animated coordinates
class AnimateMoveShiftScale(Scene):
    def construct(self):
        a = Square(side_length=0.8, color=R, **SOLID).move_to([-5.0, 2.0, 0])
        b = Circle(radius=0.4, color=G, **SOLID).move_to([-5.0, 0, 0])
        c = Rectangle(width=1.0, height=0.4, color=B, **SOLID).move_to([0, -2.5, 0])
        self.add(a, b, c)
        self.play(a.animate.move_to([4.0, 2.5, 0]), b.animate.shift(8 * RIGHT), c.animate.scale(2.5), run_time=1)
        self.wait(0.2)
        self.play(a.animate.shift(3 * DOWN).scale(0.5), b.animate.move_to(ORIGIN), run_time=0.5, rate_func=linear)
        self.wait(0.2)


class AnimatePlacement(Scene):
    def construct(self):
        base = Rectangle(width=2.0, height=1.0, color=R, **SOLID).move_to([-3.0, 1.0, 0])
        g = Square(side_length=0.6, color=G, **SOLID).move_to([4.0, -2.0, 0])
        b = Rectangle(width=1.0, height=1.0, color=B, **SOLID).move_to([2.0, 2.0, 0])
        self.add(base, g, b)
        self.play(g.animate.next_to(base, DOWN, buff=0.3), b.animate.stretch_to_fit_width(3.0), run_time=1)
        self.play(g.animate.set_x(-6.0), b.animate.to_edge(DOWN, buff=0.4), base.animate.stretch(0.5, 1), run_time=1)
        self.wait(0.2)


class TrackerDrivesShapes(Scene):
    def construct(self):
        t = ValueTracker(0)
        dot = always_redraw(lambda: Dot([-5 + 10 * t.get_value(), 2.0, 0], radius=0.25, color=R))
        bar = always_redraw(lambda: Rectangle(width=0.5 + 6 * t.get_value(), height=0.6, color=G, **SOLID)
                            .move_to([-5.0, 0, 0], aligned_edge=LEFT))
        box = Square(side_length=0.8, color=B, **SOLID).move_to([-5.0, -2.0, 0])
        box.add_updater(lambda m: m.set_x(-5 + 10 * t.get_value() ** 2))
        self.add(dot, bar, box)
        self.play(t.animate.set_value(1), run_time=1.5)
        self.play(t.animate.set_value(0.25), run_time=1, rate_func=linear)
        self.wait(0.5)


class FollowersOfMovingShapes(Scene):
    def construct(self):
        t = ValueTracker(0)
        lead = Square(side_length=0.6, color=R, **SOLID).move_to([-4.0, -1.0, 0])
        tag = Rectangle(width=1.2, height=0.3, color=G, **SOLID)
        tag.add_updater(lambda m: m.next_to(lead, UP, buff=0.2))
        link = always_redraw(lambda: Line([3.0, 3.5, 0], [3.5 + 3 * t.get_value(), 3.5 - 6 * t.get_value(), 0], color=B))
        self.add(lead, tag, link)
        self.play(lead.animate.shift(6 * RIGHT + 2 * UP), t.animate.set_value(1), run_time=2)
        self.play(lead.animate.scale(2), run_time=0.5)
        self.wait(0.2)


class ElapsedTimeUpdaters(Scene):
    def construct(self):
        clock = ValueTracker(0)
        clock.add_updater(lambda m, dt: m.increment_value(dt))
        dot = always_redraw(lambda: Dot([-5 + 4 * clock.get_value(), 2.0, 0], radius=0.25, color=R))
        tile = Square(side_length=0.8, color=G, **SOLID).move_to([-5.0, 0, 0])
        tile.add_updater(lambda m, dt: m.shift(3 * dt * RIGHT))
        bar = Rectangle(width=3.0, height=0.3, color=B, **SOLID).move_to([0, -2.0, 0])
        bar.add_updater(lambda m, dt: m.rotate(0.5 * PI * dt))
        self.add(clock, dot, tile, bar)
        # One wait: the pinned release hands an updater a zero step on the first frame of
        # every play, so time-step updaters lose a frame at each boundary between plays.
        self.wait(2)


# ---------------------------------------------------------------------------- Manim's frame clock
# Run times that are not whole frames. The pinned release shows a play, and a wait while
# a time-step updater is attached, at the times np.arange(0, run_time, 1/30), and a wait
# with none for int(run_time x 30) frames; an animation's progress on a frame is its time
# over the animation's own run time, clipped at 1; what a play ends in is first shown on
# the next play's first frame; and every play and wait hands its updaters a zero step on
# its first frame. These scenes register every frame by its absolute index and are
# compared under `frame_clock="manim"` (composite AD5); the generator asserts the frames
# of each play and wait.
class FractionalPlayAndWaits(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID).move_to([-5.0, 2.0, 0])
        b = Square(side_length=1.0, color=G, **SOLID).move_to([-5.0, 0.0, 0])
        c = Rectangle(width=2.0, height=0.5, color=B, **SOLID).move_to([-4.5, -2.0, 0])
        self.add(a, b, c)
        self.play(a.animate.shift(4 * RIGHT), run_time=0.52)
        self.wait(0.52)  # nothing steps: a frame fewer than the play before it
        b.add_updater(lambda m, dt: m.shift(3 * dt * RIGHT))
        self.wait(0.52)  # a time-step updater is attached: the play's count again
        b.clear_updaters()
        self.play(c.animate.shift(6 * RIGHT), rate_func=linear, run_time=1.37)
        self.wait(0.25)


class ShortMemberInAPlay(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID).move_to([-5.0, 2.0, 0])
        b = Circle(radius=0.5, color=G, **SOLID).move_to([-5.0, 0.0, 0])
        c = Rectangle(width=2.0, height=0.5, color=B, **SOLID).move_to([0.0, -2.0, 0])
        self.add(a, b, c)
        # The play lasts as long as its longest member; a shorter one reaches its end
        # between two frames and holds it.
        self.play(a.animate(run_time=0.52).shift(4 * RIGHT),
                  b.animate(run_time=1.3).shift(6 * RIGHT),
                  c.animate(run_time=0.8, rate_func=linear).stretch(2.0, 0))
        self.wait(0.5)


class TimeStepAcrossPlays(Scene):
    def construct(self):
        clock = ValueTracker(0)
        clock.add_updater(lambda m, dt: m.increment_value(dt))
        dot = always_redraw(lambda: Dot([-5 + 2 * clock.get_value(), 2.0, 0], radius=0.25, color=R))
        tile = Square(side_length=0.8, color=G, **SOLID).move_to([-5.0, 0, 0])
        tile.add_updater(lambda m, dt: m.shift(2 * dt * RIGHT))
        bar = Rectangle(width=2.0, height=0.3, color=B, **SOLID).move_to([-4.0, -2.0, 0])
        self.add(clock, dot, tile, bar)
        self.wait(0.5)
        self.play(bar.animate.shift(3 * RIGHT), run_time=1)
        self.play(bar.animate.shift(0.8 * DOWN), run_time=0.52)
        self.wait(0.37)
        self.wait(1)


# ---------------------------------------------------------------------------- rate functions
# In the order of use (the owner's videos, then the public corpus), three to a scene.
RATE_FUNCTIONS = [
    "linear", "smooth", "there_and_back",
    "ease_in_out_sine", "rush_into", "ease_in_quad",
    "rush_from", "ease_out_sine", "ease_in_sine",
    "ease_out_cubic", "there_and_back_with_pause", "ease_out_quad",
    "ease_out_back", "wiggle", "smoothstep",
    "ease_in_cubic", "ease_in_expo", "ease_out_bounce",
    "squish_rate_func", "lingering", "ease_in_out_cubic",
    "smoothererstep", "exponential_decay", "double_smooth",
    "slow_into", "ease_out_elastic", "ease_out_quint",
    "ease_in_out_quad", "running_start", "not_quite_there",
    "ease_out_quart", "ease_out_expo", "ease_out_circ",
    "ease_in_quint", "ease_in_quart", "ease_in_out_quint",
    "ease_in_out_quart", "ease_in_out_expo", "ease_in_out_elastic",
    "ease_in_out_circ", "ease_in_out_bounce", "ease_in_out_back",
    "ease_in_elastic", "ease_in_circ", "ease_in_bounce",
    "ease_in_back", "smootherstep",
]
# The two that take a function are registered on `smooth`.
RATE_ARGUMENTS = {"squish_rate_func": (smooth, 0.2, 0.8), "not_quite_there": (smooth, 0.7)}


def rate_function(name):
    f = getattr(rate_functions, name)
    return f(*RATE_ARGUMENTS[name]) if name in RATE_ARGUMENTS else f


class RateFunctions(Scene):
    """Three tiles start at x = -2 and shift 4 to the right in one second, each under its
    own rate function: a tile's centre is at x = -2 + 4 * rate(k / 30) on frame k. Values
    outside [0, 1] stay on screen (x from -6 to 6 for values from -1 to 2)."""
    rates: tuple = ()

    def construct(self):
        tiles = [Square(side_length=0.5, color=col, **SOLID).move_to([-2.0, y, 0])
                 for col, y in zip((R, G, B), (2.0, 0.0, -2.0))][:len(self.rates)]
        self.add(*tiles)
        self.play(*[m.animate(rate_func=rate_function(name)).shift(4 * RIGHT)
                    for m, name in zip(tiles, self.rates)], run_time=1)
        self.wait(0.2)


for _i in range(0, len(RATE_FUNCTIONS), 3):
    _name = f"RateFunctions{_i // 3 + 1:02d}"
    globals()[_name] = type(_name, (RateFunctions,), {"rates": tuple(RATE_FUNCTIONS[_i:_i + 3]),
                                                      "__module__": __name__})


# ---------------------------------------------------------------------------- animations
class FadeWithShiftAndScale(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID).move_to([-4.0, 0, 0])
        b = Circle(radius=0.6, color=G, **SOLID).move_to([0, 1.0, 0])
        c = Rectangle(width=1.5, height=0.5, color=B, **SOLID).move_to([4.0, -1.0, 0])
        self.play(FadeIn(a, shift=UP), FadeIn(b, scale=0.5), FadeIn(c), run_time=1)
        self.wait(0.2)
        self.play(FadeOut(a, shift=2 * RIGHT), FadeOut(b, scale=2), run_time=1)
        self.wait(0.2)


class CreateShapes(Scene):
    def construct(self):
        line = Line([-6.0, 2.5, 0], [2.0, 2.5, 0], color=R)
        square = Square(side_length=2.0, color=G).move_to([-3.0, -1.0, 0])
        circle = Circle(radius=1.2, color=B).move_to([3.0, -1.0, 0])
        self.play(Create(line), Create(square), Create(circle), run_time=2)
        self.wait(0.2)


class IndicateShapes(Scene):
    def construct(self):
        a = Square(side_length=1.0, color=R, **SOLID).move_to([-4.0, 0, 0])
        b = Circle(radius=0.6, color=G, **SOLID).move_to([0, 0, 0])
        c = Rectangle(width=1.6, height=0.6, color=B, **SOLID).move_to([4.0, 0, 0])
        self.add(a, b, c)
        # Indicate's own colour would leave the primaries; each keeps its colour here.
        self.play(Indicate(a, color=R), Indicate(b, color=G, scale_factor=1.5),
                  Indicate(c, color=B, rate_func=smooth), run_time=1)
        self.wait(0.2)


class LaggedGroups(Scene):
    def construct(self):
        a, b, c = [Square(side_length=0.6, color=col, **SOLID).move_to([-5.0, y, 0])
                   for col, y in zip((R, G, B), (2.0, 0.0, -2.0))]
        self.add(a, b, c)
        self.play(LaggedStart(a.animate.shift(4 * RIGHT), b.animate.shift(4 * RIGHT), c.animate.shift(4 * RIGHT),
                              lag_ratio=0.25), run_time=2)
        self.play(AnimationGroup(a.animate.shift(4 * RIGHT), b.animate.shift(4 * RIGHT),
                                 c.animate.shift(4 * RIGHT), lag_ratio=0.5, rate_func=linear), run_time=2)
        self.wait(0.2)


class GrowShapes(Scene):
    def construct(self):
        a = Square(side_length=1.6, color=R, **SOLID).move_to([-4.0, 1.0, 0])
        b = Rectangle(width=3.0, height=0.8, color=G, **SOLID).move_to([1.0, 2.0, 0])
        arrow = Arrow([-2.0, -2.0, 0], [4.0, -1.0, 0], color=B, buff=0)
        self.play(GrowFromCenter(a), GrowFromEdge(b, LEFT), GrowArrow(arrow), run_time=1)
        self.wait(0.2)


class RotateAndMoveAlongPath(Scene):
    def construct(self):
        a = Rectangle(width=2.0, height=0.5, color=R, **SOLID).move_to([-3.0, 1.0, 0])
        b = Square(side_length=0.6, color=G, **SOLID).move_to([2.0, -2.0, 0])
        path = Arc(radius=2.0, start_angle=-PI / 2, angle=PI).move_arc_center_to([2.0, 0, 0])
        c = Square(side_length=0.5, color=B, **SOLID).move_to([-5.0, -2.5, 0])
        self.add(a, b, c)
        self.play(Rotate(a, angle=PI / 2, about_point=[-3.0, 0, 0]), MoveAlongPath(b, path),
                  Rotate(c, angle=PI), run_time=2)
        self.wait(0.2)


# ---------------------------------------------------------------------------- opacity
class HalfOpacityOverBlack(Scene):
    def construct(self):
        filled = Square(side_length=2.0, color=WHITE, fill_opacity=0.5, stroke_width=0).move_to([-4.0, 0, 0])
        faded = Circle(radius=1.0, color=WHITE, **SOLID).set_opacity(0.5).move_to([0, 0, 0])
        stroked = Line([3.0, 0, 0], [6.0, 0, 0], color=WHITE, stroke_width=40, stroke_opacity=0.5)
        self.add(filled, faded, stroked)
        self.wait(0.5)
