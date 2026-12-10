"""Golden: Manim CE 0.20.1's `TransformFromCopy`, `ClockwiseTransform` and
`CounterclockwiseTransform`, frame by frame (C3 V5 M3; the runner and the golden's
fields are `_v5_morph.py`'s). `TransformFromCopy(a, b)` is `Transform(b, a)` run
backwards, so its aligned members are the target's; the other two are `Transform`s, which
leave the source wearing the target's shape (`after` records it).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_kin.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5_morph import generate  # noqa: E402

YELLOW, GREEN = {"color": "#FFFF00"}, {"color": "#83C167"}


def at(name, x, y):
    return ["do", name, "shift", [[x, y, 0.0]]]


SQUARE = [["new", "a", "Square", {"side_length": 1.2}], at("a", -2.0, 0.5)]
CIRCLE = [["new", "b", "Circle", {"radius": 0.8, "fill_opacity": 0.4}], ["do", "b", "set_color", [YELLOW]],
          at("b", 2.0, -0.5)]
# Two members copied into three: the copy of the first is repeated.
PAIR = [["new", "s0", "Square", {"side_length": 1.0}], at("s0", -2.0, 1.0),
        ["new", "s1", "Triangle"], at("s1", -2.0, -1.0), ["new", "a", "VGroup", "$s0", "$s1"]]
CIRCLES = [x for i, y in enumerate((1.5, 0.0, -1.5)) for x in
           (["new", f"c{i}", "Circle", {"radius": 0.4}], at(f"c{i}", 2.0, y))] + \
    [["do", "c1", "set_color", [GREEN]], ["new", "b", "VGroup", "$c0", "$c1", "$c2"]]
TWO_CIRCLES = [x for i, y in enumerate((1.0, -1.0)) for x in
               (["new", f"c{i}", "Circle", {"radius": 0.5}], at(f"c{i}", 2.0, y))] + \
    [["new", "b", "VGroup", "$c0", "$c1"]]


def case(name, cls, steps, after, kwargs=None, frames=15):
    return dict(name=name, frames=frames, play="f", add=["a"], after=after,
                steps=steps + [["new", "f", cls, "$a", "$b", {"run_time": frames / 30, **(kwargs or {})}]])


CASES = [
    case("TransformFromCopy: a square copied into a circle", "TransformFromCopy", SQUARE + CIRCLE, ["b", "a"]),
    case("TransformFromCopy: two members copied into three, the first repeated, under a lag", "TransformFromCopy",
         PAIR + CIRCLES, ["b", "a"], {"lag_ratio": 0.3}),
    case("TransformFromCopy: along an arc", "TransformFromCopy", SQUARE + CIRCLE, ["b", "a"], {"path_arc": 2.0}),
    case("ClockwiseTransform: by its default arc", "ClockwiseTransform", SQUARE + CIRCLE, ["a"]),
    case("CounterclockwiseTransform: a family by its default arc", "CounterclockwiseTransform",
         PAIR[:-1] + [["new", "s1", "Square", {"side_length": 0.6}], at("s1", -2.0, -1.0),
                      ["new", "a", "VGroup", "$s0", "$s1"]] + TWO_CIRCLES, ["a"]),
]

if __name__ == "__main__":
    generate("v5_transform_kin", CASES, __file__)
