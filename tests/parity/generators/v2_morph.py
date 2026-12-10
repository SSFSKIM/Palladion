"""Goldens for V2's morph alignment and warp (C3 composite AD8), made offline with Manim CE 0.20.1.

Run with the pinned release's interpreter, never as a test:
    <manim venv>/bin/python -I tests/parity/generators/v2_morph.py
It writes tests/parity/goldens/v2_align.json and v2_warp.json, read by
cpp/curve/tests/morph_test.cpp and warp_test.cpp, and v2_morph_chain.json, read by
cpp/eval/tests/morph_test.cpp. Every shape here is composed for the mechanism
it checks; the glyph-like outlines are built by hand of lines and quarter-circle cubics, from no
font. Points are x, y interleaved (z is zero throughout and dropped).

v2_align.json: pairs of shapes with what VMobject.align_points makes of them. A case that carries
"fixture" belongs to the registered fixture set of the topology-aware rule
(docs/doperpowers/ledgers/2026-12-05-p1-c3-v2-report.md); "a" morphs into "b".

v2_warp.json: outlines under Homotopy at several progresses, for the map WARP below, which
warp_test.cpp repeats; "smoothed" is the same followed by make_smooth, which is what
SmoothedVectorizedHomotopy is written to do (in the pinned release that class raises NameError:
manim/animation/movement.py imports VMobject for type checking only and asserts on it).

v2_morph_chain.json: chains of Transforms of one object (C3 AD15), played through Manim's own
Animation API (begin, interpolate, finish), so each link aligns the object as the link before
left it, padding included. Each case lists its shapes (the first is the object, each later one a
link's target) with their nine style values, its links (path arc, and the rate function's value
at the link's end), and samples: the object's points and style at a progress of one link.
"""

import json
import pathlib

import numpy as np
from manim import (
    BLUE,
    GREEN,
    PURPLE,
    RED,
    WHITE,
    YELLOW,
    Annulus,
    Arc,
    Circle,
    Homotopy,
    Line,
    RegularPolygon,
    Square,
    Transform,
    Triangle,
    VMobject,
    LEFT,
    RIGHT,
    UP,
    PI,
    linear,
    there_and_back,
    __version__,
)

assert __version__ == "0.20.1", __version__
ROOT = pathlib.Path(__file__).resolve().parents[3]
GENERATOR = "tests/parity/generators/v2_morph.py"


def xy(points):
    return [float(v) for v in np.asarray(points)[:, :2].reshape(-1)]


def write(name, cases):
    out = ROOT / "tests/parity/goldens" / name
    out.write_text(json.dumps({"manim": __version__, "generator": GENERATOR, "cases": cases}, indent=1) + "\n")
    print(out.relative_to(ROOT), len(cases), "cases")


def joined(*mobjects):
    """One VMobject whose subpaths are the given shapes', in order."""
    m = VMobject()
    for part in mobjects:
        m.append_points(part.points)
    return m


KAPPA = 4 * (np.sqrt(2) - 1) / 3  # a quarter circle's handle length over its radius


def outline(*contours):
    """Contours of lines and quarter-circle cubics. A contour is a start point and then steps:
    a point (a line to it) or (corner, point), a quarter circle to the point whose end tangents
    meet at the corner. Each contour ends with a line back to its start."""
    m = VMobject()
    for start, *steps in contours:
        m.start_new_path(np.array([*start, 0.0]))
        at = np.array(start, dtype=float)
        for step in steps:
            if isinstance(step[0], tuple):
                corner, end = (np.array(v, dtype=float) for v in step)
                h1 = at + KAPPA * (corner - at)
                h2 = end + KAPPA * (corner - end)
                m.add_cubic_bezier_curve_to(np.array([*h1, 0.0]), np.array([*h2, 0.0]), np.array([*end, 0.0]))
            else:
                end = np.array(step, dtype=float)
                m.add_line_to(np.array([*end, 0.0]))
            at = end
        m.add_line_to(np.array([*start, 0.0]))
    return m


def letter_b():
    """A "B": an outer contour drawn counter-clockwise with a notch at the waist, two holes clockwise."""
    return outline(
        [(-0.6, -1.0), (0.3, -1.0), ((0.7, -1.0), (0.7, -0.6)), (0.7, -0.5), ((0.7, -0.1), (0.3, -0.1)),
         (0.3, 0.1), ((0.6, 0.1), (0.6, 0.4)), (0.6, 0.6), ((0.6, 1.0), (0.2, 1.0)), (-0.6, 1.0)],
        [(-0.3, -0.8), (-0.3, -0.3), (0.25, -0.3), ((0.45, -0.3), (0.45, -0.5)), (0.45, -0.6),
         ((0.45, -0.8), (0.25, -0.8))],
        [(-0.3, 0.3), (-0.3, 0.75), (0.15, 0.75), ((0.35, 0.75), (0.35, 0.55)), (0.35, 0.5),
         ((0.35, 0.3), (0.15, 0.3))],
    )


def letter_d():
    """A "D": an outer contour counter-clockwise, one hole clockwise."""
    return outline(
        [(-0.6, -1.0), (0.0, -1.0), ((0.7, -1.0), (0.7, -0.3)), (0.7, 0.3), ((0.7, 1.0), (0.0, 1.0)), (-0.6, 1.0)],
        [(-0.3, -0.75), (-0.3, 0.75), (0.0, 0.75), ((0.45, 0.75), (0.45, 0.3)), (0.45, -0.3),
         ((0.45, -0.75), (0.0, -0.75))],
    )


def triangle(x):
    return RegularPolygon(3, radius=1 / np.sqrt(3)).shift(x * RIGHT)  # side 1


def fixtures():
    """The registered set. Where a shape has several contours they are listed left to right; the
    "swapped" variants list one shape's contours right to left, which Manim's rule, pairing
    subpaths by their order, tells apart."""
    disc = lambda r, x=0.0: Circle(radius=r).shift(x * RIGHT)
    square = lambda x: Square(side_length=1).shift(x * RIGHT)
    clockwise = Circle(radius=1).rotate(5 * PI / 4)
    clockwise.points = clockwise.points[::-1].copy()  # starts at 225 degrees; the square at 45
    return [
        ("1", "ring_disc", Annulus(inner_radius=0.5, outer_radius=1), disc(1)),
        ("2", "disc_two_discs", disc(1.5), joined(disc(0.6, -1), disc(0.6, 1))),
        ("2-swapped", "disc_two_discs_swapped", disc(1.5), joined(disc(0.6, 1), disc(0.6, -1))),
        ("3", "disc_enclosing_ring", disc(1), Annulus(inner_radius=1.2, outer_radius=1.6)),
        ("4", "two_squares_three_triangles", joined(square(-1.2), square(1.2)),
         joined(triangle(-1.5), triangle(0), triangle(1.5))),
        ("4-swapped", "two_squares_three_triangles_swapped", joined(square(1.2), square(-1.2)),
         joined(triangle(-1.5), triangle(0), triangle(1.5))),
        ("5", "letter_b_letter_d", letter_b(), letter_d()),
        ("6", "clockwise_circle_square", clockwise, Square(side_length=2)),
        ("7", "square_circle", Square(side_length=2), disc(1)),
    ]


def aligned(a, b):
    m1, m2 = a.copy(), b.copy()
    m1.align_points(m2)
    assert len(m1.points) == len(m2.points)
    return m1, m2


def align_cases():
    cases = []

    def add(name, a, b, fixture=None):
        m1, m2 = aligned(a, b)
        case = {"name": name, "a": xy(a.points), "b": xy(b.points),
                "aligned_a": xy(m1.points), "aligned_b": xy(m2.points)}
        if fixture is not None:
            case["fixture"] = fixture
        cases.append(case)

    for fixture, name, a, b in fixtures():
        add(name, a, b, fixture)
        add(name + "_reversed", b, a, fixture)

    poly = VMobject().set_points_as_corners([[0, 0, 0], [2, 0, 0], [2, 1, 0], [3, 3, 0]])
    bowed = VMobject()
    bowed.points = np.array([[0, 0, 0], [3, 2, 0], [-1, 2, 0], [2, 0, 0]], dtype=float)
    # Curves that add nothing at a subpath's end (Manim issue 1959), which align_points drops.
    trailing = VMobject()
    end = Line(LEFT, RIGHT + UP).points
    trailing.points = np.concatenate([end, np.repeat(end[-1:], 8, axis=0)])
    two = joined(Square(side_length=1).shift(2 * LEFT), Circle(radius=0.5).shift(2 * RIGHT))
    three = joined(Circle(radius=0.4).shift(2 * LEFT), triangle(0), Square(side_length=0.8).shift(2 * RIGHT))
    # Equal point counts and different subpaths: align_points returns both as they are.
    two_lines = joined(Line(LEFT, RIGHT), Line(LEFT + UP, RIGHT + UP), Line(2 * UP, 3 * UP), Line(3 * UP, 4 * UP))
    pairs = [
        ("circle_square", Circle(radius=1.5).shift(0.3 * RIGHT), Square(side_length=2)),
        ("square_triangle", Square(side_length=2), triangle(0.5)),
        ("arc_polyline", Arc(radius=1, start_angle=0.3, angle=2.0), poly),
        ("line_circle", Line(LEFT * 2, RIGHT * 2 + UP), Circle(radius=1)),
        ("bowed_polyline", bowed, poly),
        ("curve_in_seventeen", bowed, Circle(radius=1).insert_n_curves(9)),
        ("two_three_subpaths", two, three),
        ("trailing_null_curves", trailing, Square(side_length=2)),
        ("empty_square", VMobject(), Square(side_length=2).shift(RIGHT + UP)),
        ("equal_counts_shortcut", Square(side_length=2), two_lines),
    ]
    for name, a, b in pairs:
        add(name, a, b)
        add(name + "_reversed", b, a)
    return cases


def WARP(x, y, t):
    """The map of v2_warp.json. warp_test.cpp holds the same expression, operation for operation."""
    return (x + t * 0.25 * y * y, y + t * (0.3 * x * y - 0.1 * x * x))


def warp_cases():
    shapes = {
        "letter_b": letter_b(),  # contours that start at negative coordinates
        "letter_d_shifted": letter_d().shift(2 * RIGHT + 1.5 * UP),  # and at positive ones
        "arc": Arc(radius=1, start_angle=0.3, angle=2.0).shift(RIGHT + UP),  # open
        "line": Line(LEFT, 2 * RIGHT + UP),  # one curve
    }
    cases = []
    for name, m in shapes.items():
        for kind in ("homotopy", "smoothed"):
            for t in (0.0, 0.25, 0.5, 0.8, 1.0):
                mob = m.copy()
                anim = Homotopy(lambda x, y, z, t: (*WARP(x, y, t), z), mob, rate_func=linear)
                anim.begin()
                anim.interpolate(t)
                if kind == "smoothed":
                    mob.make_smooth()
                cases.append({"shape": name, "kind": kind, "t": t, "points": xy(m.points), "warped": xy(mob.points)})
    return cases


def style_of(m):
    """The nine style values of a morph (morph_bake.h): fill rgb and opacity, stroke rgb and
    opacity, stroke width."""
    fill, stroke = np.asarray(m.fill_rgbas)[0], np.asarray(m.stroke_rgbas)[0]
    return [float(v) for v in (*fill, *stroke, np.asarray(m.stroke_width).reshape(-1)[0])]


def chain_cases():
    def circle():
        return Circle(radius=1).set_fill(BLUE, 0.5).set_stroke(RED, 4, 1)

    def square():
        return Square(side_length=2).shift(0.25 * UP).set_fill(GREEN, 0.8).set_stroke(YELLOW, 2, 0.75)

    def tri():
        return Triangle().shift(0.5 * RIGHT).set_fill(PURPLE, 1).set_stroke(WHITE, 6, 0.5)

    def pair():  # two subpaths
        return joined(Circle(radius=0.4).shift(LEFT), Square(side_length=0.6).shift(RIGHT)).set_fill(
            RED, 0.3).set_stroke(BLUE, 3, 1)

    half = lambda t: 0.5 * t
    # (name, shapes, links: (path_arc, rate_func, the rate's value at 1), the links sampled)
    chains = [
        ("circle_square_triangle", [circle, square, tri], [(0, linear, 1.0), (0, linear, 1.0)], [1]),
        ("circle_triangle_square", [circle, tri, square], [(0, linear, 1.0), (0, linear, 1.0)], [1]),
        ("first_rate_ends_at_0", [circle, square, tri], [(0, there_and_back, 0.0), (0, linear, 1.0)], [1]),
        ("first_rate_ends_at_half", [circle, square, tri], [(0, half, 0.5), (0, linear, 1.0)], [1]),
        ("three_links", [circle, square, tri, pair], [(0, linear, 1.0)] * 3, [1, 2]),
        ("path_arcs", [circle, square, tri], [(PI / 2, linear, 1.0), (-PI / 3, linear, 1.0)], [1]),
    ]
    cases = []
    for name, makers, links, sampled in chains:
        shapes = [make() for make in makers]
        case = {"name": name, "shapes": [xy(m.points) for m in shapes], "styles": [style_of(m) for m in shapes],
                "links": [{"path_arc": arc, "rate_end": end} for arc, _, end in links], "samples": []}
        a = shapes[0].copy()
        for k, (arc, rate, end) in enumerate(links):
            assert rate(1.0) == end, (name, k)
            anim = Transform(a, shapes[k + 1].copy(), path_arc=arc, rate_func=rate)
            anim.begin()
            if k in sampled:
                for alpha in (0.25, 0.5, 0.75):
                    anim.interpolate(alpha)
                    case["samples"].append({"link": k, "alpha": alpha, "points": xy(a.points), "style": style_of(a)})
            anim.finish()
        cases.append(case)
    return cases


if __name__ == "__main__":
    write("v2_align.json", align_cases())
    write("v2_warp.json", warp_cases())
    write("v2_morph_chain.json", chain_cases())
