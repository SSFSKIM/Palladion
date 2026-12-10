"""Golden: Manim CE 0.20.1's `FadeTransform` and `FadeTransformPieces`, frame by frame
(C3 V5 M3; the runner and the golden's fields are `_v5_morph.py`'s): the aligned members
are the play's group's, the source's then the target copy's, and `after` is the target
the clean-up puts on screen.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_fade.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5_morph import generate  # noqa: E402

BLUE, RED, YELLOW, GREEN = ({"color": c} for c in ("#58C4DD", "#FC6255", "#FFFF00", "#83C167"))


def at(name, x, y):
    return ["do", name, "shift", [[x, y, 0.0]]]


SQUARE = [["new", "a", "Square", {"side_length": 1.2, "fill_opacity": 0.6}], ["do", "a", "set_fill", [BLUE]],
          at("a", -2.0, 0.5)]
WIDE = [["new", "a", "Rectangle", {"width": 2.0, "height": 0.8}], ["do", "a", "set_color", [RED]], at("a", -2.0, 0.5)]
CIRCLE = [["new", "b", "Circle", {"radius": 0.8, "fill_opacity": 1.0}], ["do", "b", "set_color", [YELLOW]],
          at("b", 2.0, -0.5)]
TWO = [["new", "s0", "Square", {"side_length": 1.0}], at("s0", -2.0, 1.0), ["new", "s1", "Triangle"],
       at("s1", -2.0, -1.0), ["do", "s1", "set_color", [GREEN]], ["new", "a", "VGroup", "$s0", "$s1"]]
THREE = [x for i, y in enumerate((1.5, 0.0, -1.5)) for x in
         (["new", f"c{i}", "Circle", {"radius": 0.3 + 0.1 * i}], at(f"c{i}", 2.0 + 0.2 * i, y))] + \
    [["do", "c1", "set_fill", [YELLOW, 0.5]], ["new", "b", "VGroup", "$c0", "$c1", "$c2"]]


def case(name, cls, steps, kwargs=None, frames=15):
    return dict(name=name, frames=frames, play="f", add=["a"], after=["b"],
                steps=steps + [["new", "f", cls, "$a", "$b", {"run_time": frames / 30, **(kwargs or {})}]])


CASES = [
    case("FadeTransform: a filled square onto a circle, stretched", "FadeTransform", SQUARE + CIRCLE),
    case("FadeTransform: a wide rectangle onto a circle, scaled to match its width", "FadeTransform",
         WIDE + CIRCLE, {"stretch": False, "dim_to_match": 0}),
    case("FadeTransform: a group onto a group, as one", "FadeTransform", TWO + THREE),
    case("FadeTransformPieces: two pieces onto three, the first repeated", "FadeTransformPieces", TWO + THREE),
    dict(name="FadeTransformPieces: three pieces onto two", frames=15, play="f", add=["b"], after=["z"],
         steps=TWO[:-1] + [["new", "z", "VGroup", "$s0", "$s1"]] + THREE +
         [["new", "f", "FadeTransformPieces", "$b", "$z", {"run_time": 0.5}]]),
    case("FadeTransform: a group onto a group, lagged over both families", "FadeTransform", TWO + THREE,
         {"lag_ratio": 0.3}),
    case("FadeTransformPieces: two pieces onto three, lagged", "FadeTransformPieces", TWO + THREE,
         {"lag_ratio": 0.25}),
    case("FadeTransform: there and back, the target arrives as built", "FadeTransform",
         SQUARE + CIRCLE + [["new", "there_and_back", "rate_there_and_back"]], {"rate_func": "$there_and_back"}),
    case("FadeTransformPieces: a square onto a circle, two leaves", "FadeTransformPieces", SQUARE + CIRCLE),
    case("FadeTransformPieces: an arrow onto an arrow, its shaft by the arrow's box and its tip by its own",
         "FadeTransformPieces", [["new", "a", "Arrow", {"start": [-3.0, 0.0, 0.0], "end": [-1.0, 1.5, 0.0]}],
                                 ["new", "b", "Arrow", {"start": [1.0, -1.0, 0.0], "end": [3.0, -0.5, 0.0]}],
                                 ["do", "b", "set_color", [RED]]]),
    dict(name="FadeTransform: onto a target already on screen, which stays put", frames=15, play="f",
         add=["a", "b"], after=["b"], steps=SQUARE + CIRCLE + [["new", "f", "FadeTransform", "$a", "$b",
                                                                  {"run_time": 0.5}]]),
]

if __name__ == "__main__":
    generate("v5_transform_fade", CASES, __file__)
