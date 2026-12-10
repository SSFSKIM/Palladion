"""The composed parity set as Palladion scripts (C3 composite, "Parity registration").

Each function is one registered scene of `registry.py`, the same content as the class
of its name in `composed_manim.py`, at 30 fps on the default theme's black: it returns
the `Scene`, ready to build. A scene is here once every milestone its `needs` name is on
trunk; `SCENES` is what is here, and `tests/parity/test_composed.py` builds each one,
evaluates its registered frames and reads them against Manim's (`goldens/v10_composed.json`)
by the registered measurement's bound.

Written in the vocabulary an author uses (`from palladion import *`), composed from the
coverage table's rows like the Manim scripts, and never from anyone's scene.
"""
from palladion import *  # noqa: F401,F403

R, G, B = PURE_RED, PURE_GREEN, PURE_BLUE
SOLID = {"fill_opacity": 1, "stroke_width": 0}


def still(*mobjects) -> Scene:
    """A scene that shows `mobjects` for half a second: what a placement scene registers
    is its frame 0."""
    scene = Scene(fps=30)
    scene.add(*mobjects)
    scene.timeline = Sequential(Wait(0.5))
    return scene


# ---------------------------------------------------------------------------- placement
def MoveToAndShift() -> Scene:
    a = Square(side_length=1.2, color=R, **SOLID).move_to([-4.5, 2.25, 0])
    b = Circle(radius=0.8, color=G, **SOLID).move_to(3 * RIGHT + 1.5 * DOWN).shift(0.75 * UP + 0.4 * LEFT)
    c = Rectangle(width=2.4, height=0.6, color=B, **SOLID).set_x(1.3).set_y(-2.9)
    return still(a, b, c)


def MoveToAlignedEdge() -> Scene:
    a = Rectangle(width=3.0, height=1.0, color=R, **SOLID).move_to([-6, 3, 0], aligned_edge=UL)
    b = Square(side_length=1.5, color=G, **SOLID).move_to(ORIGIN, aligned_edge=DOWN)
    c = Circle(radius=0.6, color=B, **SOLID).move_to(b.get_corner(DR) + [2.0, -0.5, 0], aligned_edge=LEFT)
    return still(a, b, c)


def NextTo() -> Scene:
    base = Rectangle(width=3.0, height=1.5, color=R, **SOLID).move_to([-1.0, 0.5, 0])
    right = Square(side_length=0.8, color=G, **SOLID).next_to(base, RIGHT)
    below = Circle(radius=0.5, color=B, **SOLID).next_to(base, DOWN, buff=0.6, aligned_edge=LEFT)
    return still(base, right, below)


def NextToDiagonalAndPoint() -> Scene:
    base = Circle(radius=1.1, color=R, **SOLID).move_to([0.5, -0.75, 0])
    corner = Rectangle(width=1.6, height=0.7, color=G, **SOLID).next_to(base, UR, buff=0.1)
    at_point = Square(side_length=1.0, color=B, **SOLID).next_to([-3.0, 1.5, 0], LEFT, buff=0.5)
    return still(base, corner, at_point)


def GroupPlacement() -> Scene:
    a = Square(side_length=0.8, color=R, **SOLID)
    b = Circle(radius=0.5, color=R, **SOLID).next_to(a, RIGHT, buff=0.3)
    pair = VGroup(a, b).move_to([-3.0, 1.0, 0])
    c = Rectangle(width=1.0, height=2.0, color=G, **SOLID).next_to(pair, DOWN, buff=0.4)
    d = Square(side_length=1.0, color=B, **SOLID).move_to(pair.get_center() + 5 * RIGHT)
    return still(pair, c, d)


def Arrange() -> Scene:
    a = Square(side_length=1.0, color=R, **SOLID)
    b = Rectangle(width=2.2, height=1.8, color=G, **SOLID)
    c = Circle(radius=0.4, color=B, **SOLID)
    VGroup(a, b, c).arrange(RIGHT, buff=0.4)
    return still(a, b, c)


def ArrangeDownAligned() -> Scene:
    a = Rectangle(width=3.0, height=0.5, color=R, **SOLID)
    b = Rectangle(width=1.2, height=1.1, color=G, **SOLID)
    c = Rectangle(width=2.0, height=0.8, color=B, **SOLID)
    VGroup(a, b, c).arrange(DOWN, aligned_edge=LEFT, buff=0.2).to_corner(UL, buff=0.75)
    return still(a, b, c)


def ToEdgeAndCorner() -> Scene:
    a = Square(side_length=1.0, color=R, **SOLID).to_edge(LEFT)
    b = Rectangle(width=1.8, height=0.9, color=G, **SOLID).to_corner(UR, buff=0.3)
    c = Circle(radius=0.6, color=B, **SOLID).shift(2 * RIGHT).to_edge(DOWN, buff=1.0)
    return still(a, b, c)


def ScaleAndStretch() -> Scene:
    a = Square(side_length=1.0, color=R, **SOLID).move_to([-4.5, 1.5, 0]).scale(1.5)
    a.scale(0.5, about_edge=LEFT)
    b = Rectangle(width=1.0, height=0.5, color=G, **SOLID).move_to([1.0, 1.0, 0]).scale(2, about_point=ORIGIN)
    c = Square(side_length=1.0, color=B, **SOLID).move_to([-1.0, -2.0, 0]).stretch(2.5, 0)
    c.stretch_to_fit_height(0.4)
    return still(a, b, c)


def AlignTo() -> Scene:
    base = Rectangle(width=2.0, height=3.0, color=R, **SOLID).move_to([-2.5, 0.25, 0])
    top = Square(side_length=1.0, color=G, **SOLID).move_to([1.0, -2.0, 0]).align_to(base, UP)
    left = Circle(radius=0.7, color=B, **SOLID).move_to([3.5, -1.5, 0]).align_to([4.0, 0, 0], LEFT)
    return still(base, top, left)


def FitAndRotate() -> Scene:
    a = Rectangle(width=1.0, height=0.25, color=R, **SOLID).scale_to_fit_width(3.0).move_to([-3.5, 2.0, 0])
    b = Square(side_length=1.4, color=G, **SOLID).move_to([2.0, 1.0, 0]).rotate(PI / 6)
    c = Rectangle(width=2.0, height=0.5, color=B, **SOLID).move_to([2.0, -1.0, 0])
    c.rotate(PI / 2, about_point=[0, -1.0, 0])
    return still(a, b, c)


def ArrangeInGridAndMatch() -> Scene:
    # Colours go by column, so each colour's ink is one column of the grid.
    cells = VGroup(*[
        Rectangle(width=w, height=0.6, color=col, **SOLID)
        for _ in range(2) for w, col in ((1.0, R), (1.6, G), (0.7, B))
    ])
    cells.arrange_in_grid(rows=2, cols=3, buff=(0.5, 0.3)).move_to([0, 1.5, 0])
    d = Square(side_length=0.5, color=R, **SOLID).move_to([0, -2.0, 0]).match_x(cells[0])
    e = Square(side_length=0.5, color=G, **SOLID).move_to([0, -2.0, 0]).match_width(cells[1]).match_x(cells[1])
    return still(cells, d, e)


# ---------------------------------------------------------------------------- shapes
def LineDotRectangle() -> Scene:
    line = Line([-5.0, 2.0, 0], [-1.0, 3.0, 0], color=R)
    dot = Dot(point=[2.0, 1.0, 0], radius=0.3, color=G)
    rect = Rectangle(width=3.0, height=1.0, color=B).move_to([1.0, -2.0, 0])
    return still(line, dot, rect)


def SurroundingAndRounded() -> Scene:
    inner = Square(side_length=1.0, color=R, **SOLID).move_to([-3.0, 0.5, 0])
    around = SurroundingRectangle(inner, color=G, buff=0.2)
    rounded = RoundedRectangle(corner_radius=0.3, width=2.5, height=1.2, color=B, **SOLID).move_to([2.5, -1.0, 0])
    return still(inner, around, rounded)


def PolygonArcSquare() -> Scene:
    poly = Polygon([-6.0, -1.0, 0], [-3.5, -2.5, 0], [-2.5, 0.5, 0], [-4.5, 2.0, 0], color=R, **SOLID)
    arc = Arc(radius=1.5, start_angle=PI / 6, angle=PI / 2, color=G).move_arc_center_to([0.5, -1.0, 0])
    square = Square(side_length=1.6, color=B).move_to([4.0, 1.0, 0])
    return still(poly, arc, square)


def TriangleDoubleArrowEllipse() -> Scene:
    tri = Triangle(color=R, **SOLID).move_to([-4.0, 1.0, 0])
    double = DoubleArrow([-1.5, 2.5, 0], [2.5, 2.5, 0], color=G, buff=0)
    ellipse = Ellipse(width=3.0, height=1.2, color=B, **SOLID).move_to([2.0, -1.5, 0])
    return still(tri, double, ellipse)


def GroupsReduceDifferentPoints() -> Scene:
    # A filled cubic whose handles lie outside its anchors: a VGroup's box is of the
    # anchors, a Group's of every point, and next_to shows the difference.
    def bow(y):  # by the path methods: a path's points are not assigned here (root I1)
        m = VMobject(color=R, **SOLID)
        m.start_new_path([-3, y, 0])
        return m.add_cubic_bezier_curve_to([-4.5, y + 2, 0], [0.5, y + 2, 0], [-1, y, 0])

    upper, lower = bow(1.0), bow(-2.5)
    beside_anchors = Square(side_length=0.6, color=G, **SOLID).next_to(VGroup(upper), RIGHT, buff=0.5)
    beside_points = Square(side_length=0.6, color=B, **SOLID).next_to(Group(lower), RIGHT, buff=0.5)
    return still(upper, lower, beside_anchors, beside_points)


def CircleArrowDashedLine() -> Scene:
    circle = Circle(radius=1.25, color=R).move_to([-4.0, 0.5, 0])
    arrow = Arrow([-1.0, -2.0, 0], [2.0, 1.0, 0], color=G, buff=0)
    dashed = DashedLine([3.0, 3.0, 0], [6.0, -1.0, 0], color=B)
    return still(circle, arrow, dashed)


# ---------------------------------------------------------------------------- animated coordinates
# Manim's `self.play(*animations, run_time=..., rate_func=...)` sets those on each
# animation: here each `.animate(...)` carries them, and the play is a `Parallel`.
def played(mobjects, *items) -> Scene:
    scene = Scene(fps=30)
    scene.add(*mobjects)
    scene.timeline = Sequential(*items)
    return scene


def AnimateMoveShiftScale() -> Scene:
    a = Square(side_length=0.8, color=R, **SOLID).move_to([-5.0, 2.0, 0])
    b = Circle(radius=0.4, color=G, **SOLID).move_to([-5.0, 0, 0])
    c = Rectangle(width=1.0, height=0.4, color=B, **SOLID).move_to([0, -2.5, 0])
    fast = {"run_time": 0.5, "rate_func": linear}
    return played([a, b, c],
                  Parallel(a.animate.move_to([4.0, 2.5, 0]), b.animate.shift(8 * RIGHT), c.animate.scale(2.5)),
                  Wait(0.2),
                  Parallel(a.animate(**fast).shift(3 * DOWN).scale(0.5), b.animate(**fast).move_to(ORIGIN)),
                  Wait(0.2))


def AnimatePlacement() -> Scene:
    base = Rectangle(width=2.0, height=1.0, color=R, **SOLID).move_to([-3.0, 1.0, 0])
    g = Square(side_length=0.6, color=G, **SOLID).move_to([4.0, -2.0, 0])
    b = Rectangle(width=1.0, height=1.0, color=B, **SOLID).move_to([2.0, 2.0, 0])
    return played([base, g, b],
                  Parallel(g.animate.next_to(base, DOWN, buff=0.3), b.animate.stretch_to_fit_width(3.0)),
                  Parallel(g.animate.set_x(-6.0), b.animate.to_edge(DOWN, buff=0.4), base.animate.stretch(0.5, 1)),
                  Wait(0.2))


def TrackerDrivesShapes() -> Scene:
    # always_redraw's shapes are built once from the tracker's value, and the updater's
    # placement is the placement of an expression: nothing runs per frame.
    t = ValueTracker(0)
    dot = Dot([-5 + 10 * t.get_value(), 2.0, 0], radius=0.25, color=R)
    bar = Rectangle(width=0.5 + 6 * t.get_value(), height=0.6, color=G, **SOLID).move_to([-5.0, 0, 0],
                                                                                         aligned_edge=LEFT)
    box = Square(side_length=0.8, color=B, **SOLID).move_to([-5.0, -2.0, 0]).set_x(-5 + 10 * t.get_value() ** 2)
    return played([dot, bar, box],
                  t.animate(run_time=1.5).set_value(1),
                  t.animate(run_time=1, rate_func=linear).set_value(0.25),
                  Wait(0.5))


def FollowersOfMovingShapes() -> Scene:
    t = ValueTracker(0)
    lead = Square(side_length=0.6, color=R, **SOLID).move_to([-4.0, -1.0, 0])
    tag = Rectangle(width=1.2, height=0.3, color=G, **SOLID).next_to(lead.live, UP, buff=0.2)
    link = Line([3.0, 3.5, 0], [3.5 + 3 * t.get_value(), 3.5 - 6 * t.get_value(), 0], color=B)
    return played([lead, tag, link],
                  Parallel(lead.animate(run_time=2).shift(6 * RIGHT + 2 * UP), t.animate(run_time=2).set_value(1)),
                  lead.animate(run_time=0.5).scale(2),
                  Wait(0.2))


def LaggedGroups() -> Scene:
    a, b, c = [Square(side_length=0.6, color=col, **SOLID).move_to([-5.0, y, 0])
               for col, y in zip((R, G, B), (2.0, 0.0, -2.0))]
    return played([a, b, c],
                  LaggedStart(a.animate.shift(4 * RIGHT), b.animate.shift(4 * RIGHT), c.animate.shift(4 * RIGHT),
                              lag_ratio=0.25, run_time=2),
                  AnimationGroup(a.animate.shift(4 * RIGHT), b.animate.shift(4 * RIGHT), c.animate.shift(4 * RIGHT),
                                 lag_ratio=0.5, rate_func=linear, run_time=2),
                  Wait(0.2))


# ---------------------------------------------------------------------------- animations
# Manim's `self.play(*anims, run_time=1)` sets the run time on each animation; an
# animation that introduces its mobject (a fade in, a creation) needs no `add` first.
def FadeWithShiftAndScale() -> Scene:
    a = Square(side_length=1.0, color=R, **SOLID).move_to([-4.0, 0, 0])
    b = Circle(radius=0.6, color=G, **SOLID).move_to([0, 1.0, 0])
    c = Rectangle(width=1.5, height=0.5, color=B, **SOLID).move_to([4.0, -1.0, 0])
    return played([],
                  Parallel(FadeIn(a, shift=UP), FadeIn(b, scale=0.5), FadeIn(c)),
                  Wait(0.2),
                  Parallel(FadeOut(a, shift=2 * RIGHT), FadeOut(b, scale=2)),
                  Wait(0.2))


def CreateShapes() -> Scene:
    line = Line([-6.0, 2.5, 0], [2.0, 2.5, 0], color=R)
    square = Square(side_length=2.0, color=G).move_to([-3.0, -1.0, 0])
    circle = Circle(radius=1.2, color=B).move_to([3.0, -1.0, 0])
    return played([],
                  Parallel(Create(line, run_time=2), Create(square, run_time=2), Create(circle, run_time=2)),
                  Wait(0.2))


def IndicateShapes() -> Scene:
    a = Square(side_length=1.0, color=R, **SOLID).move_to([-4.0, 0, 0])
    b = Circle(radius=0.6, color=G, **SOLID).move_to([0, 0, 0])
    c = Rectangle(width=1.6, height=0.6, color=B, **SOLID).move_to([4.0, 0, 0])
    return played([a, b, c],
                  Parallel(Indicate(a, color=R), Indicate(b, color=G, scale_factor=1.5),
                           Indicate(c, color=B, rate_func=smooth)),
                  Wait(0.2))


def GrowShapes() -> Scene:
    a = Square(side_length=1.6, color=R, **SOLID).move_to([-4.0, 1.0, 0])
    b = Rectangle(width=3.0, height=0.8, color=G, **SOLID).move_to([1.0, 2.0, 0])
    arrow = Arrow([-2.0, -2.0, 0], [4.0, -1.0, 0], color=B, buff=0)
    return played([],
                  Parallel(GrowFromCenter(a), GrowFromEdge(b, LEFT), GrowArrow(arrow)),
                  Wait(0.2))


def RotateAndMoveAlongPath() -> Scene:
    a = Rectangle(width=2.0, height=0.5, color=R, **SOLID).move_to([-3.0, 1.0, 0])
    b = Square(side_length=0.6, color=G, **SOLID).move_to([2.0, -2.0, 0])
    path = Arc(radius=2.0, start_angle=-PI / 2, angle=PI).move_arc_center_to([2.0, 0, 0])
    c = Square(side_length=0.5, color=B, **SOLID).move_to([-5.0, -2.5, 0])
    return played([a, b, c],
                  Parallel(Rotate(a, angle=PI / 2, about_point=[-3.0, 0, 0], run_time=2),
                           MoveAlongPath(b, path, run_time=2), Rotate(c, angle=PI, run_time=2)),
                  Wait(0.2))


# ---------------------------------------------------------------------------- rate functions
# The order of `composed_manim.RATE_FUNCTIONS`, three to a scene; the two that take a
# function are registered on `smooth`.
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
RATE_ARGUMENTS = {"squish_rate_func": (smooth, 0.2, 0.8), "not_quite_there": (smooth, 0.7)}


def rate_function(name):
    f = globals()[name]
    return f(*RATE_ARGUMENTS[name]) if name in RATE_ARGUMENTS else f


def rate_scene(rates):
    def scene() -> Scene:
        """Up to three tiles start at x = -2 and shift 4 to the right in one second, each
        under its own rate function."""
        tiles = [Square(side_length=0.5, color=col, **SOLID).move_to([-2.0, y, 0])
                 for col, y in zip((R, G, B), (2.0, 0.0, -2.0))][:len(rates)]
        return played(tiles,
                      Parallel(*[m.animate(rate_func=rate_function(name)).shift(4 * RIGHT)
                                 for m, name in zip(tiles, rates)]),
                      Wait(0.2))
    return scene


RATE_SCENES = {f"RateFunctions{i // 3 + 1:02d}": rate_scene(tuple(RATE_FUNCTIONS[i:i + 3]))
               for i in range(0, len(RATE_FUNCTIONS), 3)}
for _name, _scene in RATE_SCENES.items():
    _scene.__name__ = _scene.__qualname__ = _name


# ---------------------------------------------------------------------------- opacity
def HalfOpacityOverBlack() -> Scene:
    filled = Square(side_length=2.0, color=WHITE, fill_opacity=0.5, stroke_width=0).move_to([-4.0, 0, 0])
    faded = Circle(radius=1.0, color=WHITE, **SOLID).set_opacity(0.5).move_to([0, 0, 0])
    stroked = Line([3.0, 0, 0], [6.0, 0, 0], color=WHITE, stroke_width=40, stroke_opacity=0.5)
    return still(filled, faded, stroked)


SCENES = {f.__name__: f for f in (
    MoveToAndShift, MoveToAlignedEdge, NextTo, NextToDiagonalAndPoint, GroupPlacement, Arrange, ArrangeDownAligned,
    ToEdgeAndCorner, ScaleAndStretch, AlignTo, FitAndRotate, ArrangeInGridAndMatch, LineDotRectangle,
    SurroundingAndRounded, PolygonArcSquare, TriangleDoubleArrowEllipse, GroupsReduceDifferentPoints,
    HalfOpacityOverBlack, CircleArrowDashedLine, AnimateMoveShiftScale, AnimatePlacement, TrackerDrivesShapes,
    FollowersOfMovingShapes, LaggedGroups, FadeWithShiftAndScale, CreateShapes, IndicateShapes, GrowShapes,
    RotateAndMoveAlongPath, *RATE_SCENES.values())}

# Every registered scene not in `SCENES`, with what its script waits for. A name is a
# name of `from palladion import *`, written `Name(p, q)` where the script needs those
# parameters of it too, and is checked: once every name a scene waits for is there, its
# script is owed (`tests/parity/parity_owed.py` reports it). A milestone in angle brackets
# has no name to check yet, so its scene is never reported owed: V10 reads those again by
# hand at each rerun. Nothing is written around a missing name.
WAITS = {
    "ShortMemberInAPlay": ("Scene(frame_clock)",),
    "FractionalPlayAndWaits": ("Scene(frame_clock)", "<V5.M5: a time-step updater and its zero step>"),
    "ElapsedTimeUpdaters": ("<V5.M5: a time-step updater>",),
    "TimeStepAcrossPlays": ("Scene(frame_clock)", "<V5.M5: a time-step updater and its zero step>"),
}
