"""Golden: Manim CE 0.20.1's `ReplacementTransform` of families, frame by frame (C3 V5
M3; the runner and the golden's fields are `_v5_morph.py`'s): `Transform.begin`'s
family alignment, null and repeated members included, then each aligned member's
interpolation, and the target in the source's place after the clean-up.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_family.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5_morph import generate  # noqa: E402

BLUE, RED, YELLOW, GREEN = ({"color": c} for c in ("#58C4DD", "#FC6255", "#FFFF00", "#83C167"))


def at(name, x, y):
    return ["do", name, "shift", [[x, y, 0.0]]]


def shapes(prefix, specs):
    """`new` steps for shapes named prefix0, prefix1, ... at the given places."""
    out = []
    for i, (cls, kw, x, y) in enumerate(specs):
        n = f"{prefix}{i}"
        out += [["new", n, cls, kw], at(n, x, y)]
    return out


TWO = shapes("s", [("Square", {"side_length": 1.0}, -2.0, 1.0), ("Circle", {"radius": 0.5}, -2.0, -1.0)])
THREE = shapes("t", [("Triangle", {}, 2.0, 1.5), ("Square", {"side_length": 0.8}, 2.0, 0.0),
                     ("Circle", {"radius": 0.4}, 2.0, -1.5)])
TWO_FILLED = shapes("s", [("Square", {"side_length": 1.0, "fill_opacity": 0.5}, -2.0, 1.0),
                          ("Circle", {"radius": 0.5, "fill_opacity": 0.5}, -2.0, -1.0)]) + \
    [["do", "s0", "set_fill", [BLUE]], ["do", "s1", "set_color", [RED]]]
THREE_FILLED = shapes("t", [("Triangle", {"fill_opacity": 0.5}, 2.0, 1.5),
                            ("Square", {"side_length": 0.8, "fill_opacity": 0.5}, 2.0, 0.0),
                            ("Circle", {"radius": 0.4, "fill_opacity": 0.5}, 2.0, -1.5)]) + \
    [["do", "t0", "set_color", [YELLOW]], ["do", "t2", "set_fill", [GREEN]]]


def group(name, *members):
    return [["new", name, "VGroup", *[f"${m}" for m in members]]]


def case(name, frames, steps, kwargs=None):
    return dict(name=name, frames=frames, play="f", add=["a"], after=["b"],
                steps=steps + [["new", "f", "ReplacementTransform", "$a", "$b", kwargs or {}]])


CASES = [
    case("two members into three: the first repeated as a faded copy", 15,
         TWO + THREE + group("a", "s0", "s1") + group("b", "t0", "t1", "t2"), {"run_time": 0.5}),
    case("three members into two: the source of the repeat fades out as it arrives", 15,
         THREE + TWO + group("a", "t0", "t1", "t2") + group("b", "s0", "s1"), {"run_time": 0.5}),
    case("filled members in one proportion, the first repeated", 15,
         TWO_FILLED + THREE_FILLED + group("a", "s0", "s1") + group("b", "t0", "t1", "t2"), {"run_time": 0.5}),
    case("a path into a group of two: pushed into a group of itself", 15,
         TWO + THREE + [["let", "a", "t1", "copy", [], {}]] +
         group("b", "s0", "s1"), {"run_time": 0.5}),
    case("a group of two into a path", 15,
         TWO + THREE + group("a", "s0", "s1") + [["let", "b", "t0", "copy", [], {}]], {"run_time": 0.5}),
    case("a line into an arrow: the tip grows from the line's centre", 15,
         [["new", "a", "Line", [-2.0, -1.0, 0.0], [1.0, 1.0, 0.0]],
          ["new", "b", "Arrow", [-1.0, 1.5, 0.0], [2.0, -0.5, 0.0]], ["do", "b", "set_color", [YELLOW]]],
         {"run_time": 0.5}),
    case("an arrow into a line: the tip shrinks to the line's centre", 15,
         [["new", "a", "Arrow", [-2.0, -1.0, 0.0], [1.0, 1.0, 0.0]],
          ["new", "b", "Line", [-1.0, 1.5, 0.0], [2.0, -0.5, 0.0]], ["do", "b", "set_color", [GREEN]]],
         {"run_time": 0.5}),
    case("nested groups of different shapes", 15,
         TWO + THREE + shapes("u", [("Square", {"side_length": 0.6}, 0.0, 2.5), ("Circle", {"radius": 0.3}, 0.0, -2.5)])
         + group("g", "s0", "s1") + group("a", "g", "u0") + group("h", "t1", "t2", "u1") + group("b", "t0", "h"),
         {"run_time": 0.5}),
    case("a lag over three members", 15,
         THREE + shapes("s", [("Square", {}, -2.0, 1.5), ("Circle", {}, -2.0, 0.0), ("Triangle", {}, -2.0, -1.5)])
         + group("a", "s0", "s1", "s2") + group("b", "t0", "t1", "t2"), {"run_time": 0.5, "lag_ratio": 0.3}),
    case("a family along an arc", 15,
         TWO + THREE + group("a", "s0", "s1") + group("b", "t0", "t1"), {"run_time": 0.5, "path_arc": 1.2}),
    case("a turned line into an arrow: the tip grows from the middle of the turned line's box", 15,
         [["new", "a", "Line", [-2.0, -1.0, 0.0], [1.0, 1.0, 0.0]], ["do", "a", "rotate", [0.6]],
          ["new", "b", "Arrow", [-1.0, 1.5, 0.0], [2.0, -0.5, 0.0]], ["do", "b", "set_color", [YELLOW]]],
         {"run_time": 0.5}),
    case("an empty group into a group of two: they grow from points at the origin", 15,
         TWO + group("a") + group("b", "s0", "s1"), {"run_time": 0.5}),
    case("a group of two into an empty group: they shrink to points at the origin", 15,
         TWO + group("a", "s0", "s1") + group("b"), {"run_time": 0.5}),
    case("an empty group inside a family, facing a group of two", 15,
         TWO + THREE + group("e") + group("a", "s0", "e") + group("h", "t1", "t2") + group("b", "t0", "h"),
         {"run_time": 0.5}),
]

if __name__ == "__main__":
    generate("v5_transform_family", CASES, __file__)
