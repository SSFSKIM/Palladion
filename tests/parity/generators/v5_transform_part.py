"""Golden: Manim CE 0.20.1's morphs of a part drawn inside an owner, frame by frame (C3
V5 M3; the runner and the golden's fields are `_v5_morph.py`'s): `ReplacementTransform`,
`TransformFromCopy`, `FadeTransform` and `FadeTransformPieces` whose source is a member
of a group on screen (`g`, of a square, the part and a triangle, apart). The owner and
its other members stay drawn; `after` is what the clean-up leaves in the part's place,
and `cast` everything the scene draws at each frame.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_part.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5_morph import generate  # noqa: E402

BLUE, RED, YELLOW, GREEN = ({"color": c} for c in ("#58C4DD", "#FC6255", "#FFFF00", "#83C167"))


def at(name, x, y):
    return ["do", name, "shift", [[x, y, 0.0]]]


def owner(part: list) -> list:
    """`g`: a square, the part `p` (built by `part`), a triangle, side by side."""
    return [["new", "s", "Square", {"side_length": 0.8, "fill_opacity": 0.5}], ["do", "s", "set_fill", [BLUE]],
            at("s", -3.0, -1.5), *part,
            ["new", "r", "Triangle", {"fill_opacity": 0.5}], ["do", "r", "scale", [0.5]], at("r", 3.0, -1.5),
            ["new", "g", "VGroup", "$s", "$p", "$r"]]


CIRCLE = [["new", "p", "Circle", {"radius": 0.5, "fill_opacity": 0.8}], ["do", "p", "set_color", [YELLOW]],
          at("p", 0.0, -1.5)]
PAIR = [["new", "p0", "Circle", {"radius": 0.4}], at("p0", -0.6, -1.5), ["new", "p1", "Square", {"side_length": 0.6}],
        ["do", "p1", "set_color", [GREEN]], at("p1", 0.6, -1.5), ["new", "p", "VGroup", "$p0", "$p1"]]
SQUARE = [["new", "p", "Square", {"side_length": 0.9, "fill_opacity": 0.8}], ["do", "p", "set_color", [YELLOW]],
          at("p", 0.0, -1.5)]
DISC = [["new", "t", "Circle", {"radius": 0.7, "fill_opacity": 0.6}], ["do", "t", "set_fill", [RED]], at("t", 1.0, 1.5)]
TARGET = [["new", "t", "Square", {"side_length": 1.2, "fill_opacity": 0.6}], ["do", "t", "set_fill", [RED]],
          at("t", 1.0, 1.5)]
THREE = [x for i, x0 in enumerate((-1.0, 0.0, 1.0)) for x in
         (["new", f"t{i}", "Circle", {"radius": 0.3}], at(f"t{i}", x0, 1.5))] + \
    [["do", "t1", "set_color", [RED]], ["new", "t", "VGroup", "$t0", "$t1", "$t2"]]


def case(name, cls, part, target, after, kwargs=None, frames=15):
    return dict(name=name, frames=frames, play="f", add=["g"], after=after, cast=True,
                steps=owner(part) + target + [["new", "f", cls, "$p", "$t",
                                               {"run_time": frames / 30, **(kwargs or {})}]])


CASES = [
    case("ReplacementTransform: a circle inside a group into a square", "ReplacementTransform", CIRCLE, TARGET,
         ["t"]),
    case("ReplacementTransform: a group inside a group into three circles, lagged", "ReplacementTransform", PAIR,
         THREE, ["t"], {"lag_ratio": 0.3}),
    # Manim's TransformFromCopy animates the target (aligned with a copy of the part), so it
    # arrives with the larger point count: a target of more points arrives as built
    case("TransformFromCopy: a square inside a group copied into a circle", "TransformFromCopy", SQUARE, DISC,
         ["t", "p"]),
    case("FadeTransform: a circle inside a group onto a square", "FadeTransform", CIRCLE, TARGET, ["t"]),
    case("FadeTransformPieces: a group inside a group onto three circles", "FadeTransformPieces", PAIR, THREE,
         ["t"]),
]

if __name__ == "__main__":
    generate("v5_transform_part", CASES, __file__)
