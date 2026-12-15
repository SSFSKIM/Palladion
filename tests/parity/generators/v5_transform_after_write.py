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
]

if __name__ == "__main__":
    generate("v5_transform_after_write", CASES, __file__)
