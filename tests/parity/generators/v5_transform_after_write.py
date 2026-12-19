"""Golden: Manim CE 0.20.1's `ReplacementTransform` of families after an animation that drew
or changed its source (a `Write`, a `DrawBorderThenFill`, an `.animate.set_stroke`), frame by
frame (C3 V5; the runner and the golden's fields are `_v5_morph.py`'s, with `before`).

The morph aligns a repeated member as a faded copy, so each end's paint enters its drawn
alpha: these cases pin what Manim's morph starts from once the animation before it has
finished (a `Write` leaves its subject as authored; a `set_stroke` at the value it sets).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_after_write.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5_morph import generate  # noqa: E402


def at(name, x, y):
    return ["do", name, "shift", [[x, y, 0.0]]]


def shapes(prefix, specs):
    out = []
    for i, (cls, kw, x, y) in enumerate(specs):
        n = f"{prefix}{i}"
        out += [["new", n, cls, kw], at(n, x, y)]
    return out


def group(name, *members):
    return [["new", name, "VGroup", *[f"${m}" for m in members]]]


TWO = shapes("s", [("Square", {"side_length": 1.0}, -2.0, 1.0), ("Circle", {"radius": 0.5}, -2.0, -1.0)])
THREE = shapes("t", [("Triangle", {}, 2.0, 1.5), ("Square", {"side_length": 0.8}, 2.0, 0.0),
                     ("Circle", {"radius": 0.4}, 2.0, -1.5)])
# fill and stroke at 0.5 at the source, 1 at the target: one ratio, so the faded copy's alpha
# reads the paint of both ends
TWO_HALF = shapes("s", [("Square", {"side_length": 1.0, "fill_opacity": 0.5}, -2.0, 1.0),
                        ("Circle", {"radius": 0.5, "fill_opacity": 0.5}, -2.0, -1.0)]) + \
    [["do", "s0", "set_stroke", [], {"opacity": 0.5}], ["do", "s1", "set_stroke", [], {"opacity": 0.5}]]
THREE_FULL = shapes("t", [("Triangle", {"fill_opacity": 1.0}, 2.0, 1.5),
                          ("Square", {"side_length": 0.8, "fill_opacity": 1.0}, 2.0, 0.0),
                          ("Circle", {"radius": 0.4, "fill_opacity": 1.0}, 2.0, -1.5)])
MORPH = ["new", "f", "ReplacementTransform", "$a", "$b", {"run_time": 0.5}]


def last_square(prefix, fill, half_stroke: bool, x: float):
    kw = {"side_length": 0.8, "fill_opacity": fill} if half_stroke else \
        {"side_length": 0.8, "fill_opacity": fill, "stroke_width": 0}
    out = shapes(prefix, [("Circle", {"radius": 0.4}, x, 1.5), ("Triangle", {}, x, 0.0), ("Square", kw, x, -1.5)])
    return out + ([["do", f"{prefix}2", "set_stroke", [], {"opacity": fill}]] if half_stroke else [])


LAST_HALF = last_square("s", 0.5, True, -2.0) + group("a", "s0", "s1", "s2")
LAST_NO_WIDTH = last_square("s", 0.5, False, -2.0) + group("a", "s0", "s1", "s2")
LAST_TARGET = last_square("t", 1.0, True, 2.0) + [["new", "t3", "Square", {"side_length": 0.8, "fill_opacity": 1.0}],
                                                   at("t3", 2.0, -2.5)] \
    + group("h", "t2", "t3") + group("b", "t0", "t1", "h")
LAST_TARGET_NO_WIDTH = last_square("t", 1.0, False, 2.0) \
    + [["new", "t3", "Square", {"side_length": 0.8, "fill_opacity": 1.0, "stroke_width": 0}], at("t3", 2.0, -2.5)] \
    + group("h", "t2", "t3") + group("b", "t0", "t1", "h")


def case(name, steps, before, add=()):
    """A `Write` brings its subject on (nothing added before); an `.animate` changes one on screen."""
    return dict(name=name, frames=15, play="f", add=list(add), after=["b"], before=[before], steps=steps + [MORPH])


CASES = [
    case("Write, then two members into three: the first repeated as a faded copy",
         TWO + THREE + group("a", "s0", "s1") + group("b", "t0", "t1", "t2")
         + [["new", "w", "Write", "$a", {"run_time": 0.5}]], "w"),
    case("Write, then filled members at half opacity into three at full, the first repeated",
         TWO_HALF + THREE_FULL + group("a", "s0", "s1") + group("b", "t0", "t1", "t2")
         + [["new", "w", "Write", "$a", {"run_time": 0.5}]], "w"),
    case("DrawBorderThenFill, then filled members at half opacity into three at full",
         TWO_HALF + THREE_FULL + group("a", "s0", "s1") + group("b", "t0", "t1", "t2")
         + [["new", "w", "DrawBorderThenFill", "$a", {"run_time": 0.5}]], "w"),
    case("the stroke set to half opacity by .animate, then a square into two circles",
         shapes("s", [("Square", {"side_length": 1.0}, -2.0, 0.0)])
         + shapes("t", [("Circle", {"radius": 0.5}, 2.0, 1.0), ("Circle", {"radius": 0.5}, 2.0, -1.0)])
         + group("a", "s0") + group("b", "t0", "t1")
         + [["let", "nb", "s0", "animate", [], {"run_time": 0.5}], ["let", "w", "nb", "set_stroke", [], {"opacity": 0.5}]],
         "w", add=["a"]),
    # Write's default lag (0.2 over three members) ends the last member at 0.9999999999999999, so its
    # paint is 1e-16 off the authored value (a half fill 0.4999999999999999); the square, written last,
    # is repeated (pushed into a group of itself facing two squares)
    case("Write by its default lag over three, then the square written last repeated: half fill and stroke",
         LAST_HALF + LAST_TARGET + [["new", "w", "Write", "$a"]], "w"),
    case("Write by its default lag over three, then the square written last repeated: no stroke width",
         LAST_NO_WIDTH + LAST_TARGET_NO_WIDTH + [["new", "w", "Write", "$a"]], "w"),
]

if __name__ == "__main__":
    generate("v5_transform_after_write", CASES, __file__)
