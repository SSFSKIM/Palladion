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
    HalfOpacityOverBlack)}

# A scene whose milestones are on trunk and whose script still cannot be written: the name
# of the vocabulary it waits for. Nothing is written around a missing name.
PENDING = {"CircleArrowDashedLine": "DashedLine"}
