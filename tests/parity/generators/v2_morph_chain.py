"""Goldens for chains of morphs (C3 composite AD15), made offline with Manim CE 0.20.1.

Run with the pinned release's interpreter, never as a test:
    <manim venv>/bin/python -I tests/parity/generators/v2_morph_chain.py
It writes tests/parity/goldens/v2_morph_chain.json, read by cpp/eval/tests/morph_test.cpp.
Points are x, y interleaved (z is zero throughout and dropped).

Chains of Transforms of one object, played through Manim's own Animation API (begin,
interpolate, finish), so each link aligns the object as the link before left it, padding
included. Each case lists its shapes (the first is the object, each later one a link's target)
with their nine style values (fill rgb and opacity, stroke rgb and opacity, stroke width), its
links (path arc, and the rate function's value at the link's end, which is all a later link
reads), and samples: the object's points and style at a progress of one link.
"""

import json
import pathlib

import numpy as np
from manim import (
    BLUE,
    GREEN,
    LEFT,
    PI,
    PURPLE,
    RED,
    RIGHT,
    UP,
    WHITE,
    YELLOW,
    Circle,
    Square,
    Transform,
    Triangle,
    VMobject,
    linear,
    there_and_back,
    __version__,
)

assert __version__ == "0.20.1", __version__
ROOT = pathlib.Path(__file__).resolve().parents[3]
GENERATOR = "tests/parity/generators/v2_morph_chain.py"


def xy(points):
    return [float(v) for v in np.asarray(points)[:, :2].reshape(-1)]


def joined(*mobjects):
    """One VMobject whose subpaths are the given shapes', in order."""
    m = VMobject()
    for part in mobjects:
        m.append_points(part.points)
    return m


def style_of(m):
    fill, stroke = np.asarray(m.fill_rgbas)[0], np.asarray(m.stroke_rgbas)[0]
    return [float(v) for v in (*fill, *stroke, np.asarray(m.stroke_width).reshape(-1)[0])]


def circle():
    return Circle(radius=1).set_fill(BLUE, 0.5).set_stroke(RED, 4, 1)


def square():
    return Square(side_length=2).shift(0.25 * UP).set_fill(GREEN, 0.8).set_stroke(YELLOW, 2, 0.75)


def tri():
    return Triangle().shift(0.5 * RIGHT).set_fill(PURPLE, 1).set_stroke(WHITE, 6, 0.5)


def pair():  # two subpaths
    return joined(Circle(radius=0.4).shift(LEFT), Square(side_length=0.6).shift(RIGHT)).set_fill(
        RED, 0.3).set_stroke(BLUE, 3, 1)


def reversed_pair():  # the pair's subpaths in the other order: the square first
    return joined(Square(side_length=0.6).shift(RIGHT), Circle(radius=0.4).shift(LEFT)).set_fill(
        RED, 0.3).set_stroke(BLUE, 3, 1)


def half(t):
    return 0.5 * t


# (name, shapes, links: (path_arc, rate_func, the rate's value at 1), the links sampled)
CHAINS = [
    ("circle_square_triangle", [circle, square, tri], [(0, linear, 1.0), (0, linear, 1.0)], [1]),
    ("circle_triangle_square", [circle, tri, square], [(0, linear, 1.0), (0, linear, 1.0)], [1]),
    ("first_rate_ends_at_0", [circle, square, tri], [(0, there_and_back, 0.0), (0, linear, 1.0)], [1]),
    ("first_rate_ends_at_half", [circle, square, tri], [(0, half, 0.5), (0, linear, 1.0)], [1]),
    ("three_links", [circle, square, tri, pair], [(0, linear, 1.0)] * 3, [1, 2]),
    ("path_arcs", [circle, square, tri], [(PI / 2, linear, 1.0), (-PI / 3, linear, 1.0)], [1]),
    # The held circle carries the null curves of the pair's unmatched subpath into the next link:
    # with them it holds as many curves as the reversed pair (taken as aligned), where a circle
    # without them would pair its curves with the square's and align to another count.
    ("pair_circle_reversed_pair", [pair, circle, reversed_pair], [(0, linear, 1.0), (0, linear, 1.0)], [1]),
]


def chain_cases():
    cases = []
    for name, makers, links, sampled in CHAINS:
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
    out = ROOT / "tests/parity/goldens/v2_morph_chain.json"
    cases = chain_cases()
    out.write_text(json.dumps({"manim": __version__, "generator": GENERATOR, "cases": cases}, indent=1) + "\n")
    print(out.relative_to(ROOT), len(cases), "cases")
