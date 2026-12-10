"""Golden: Manim CE 0.20.1's GrowFromCenter, GrowFromEdge, GrowFromPoint and Indicate of
an Arrow, which edit a copy with the arrow's own `scale` (the line scaled, the tips kept
at their size, the stroke following the line's length), frame by frame (C3 V5, task 19;
the runner and the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_arrow_scale.py

A grower of a DoubleArrow has no golden: its start is the double arrow scaled by 0, whose
second tip pulls the point its line became out to its base or not by a rounding that
differs between machines (refused on Palladion's side, `_arrow.refuse_double_at_zero`).
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

# Pointing right: a grower's start turns the tip a half turn (to point at angle π).
RIGHTWARD = [["new", "ar", "Arrow", [-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]]]
SLANTED = [["new", "ar", "Arrow", [-1.0, -1.0, 0.0], [2.0, 1.0, 0.0]]]
# Short enough that its stroke is thinned by its length (5 x 0.6 = 3 < 6): it follows the length.
SHORT = [["new", "ar", "Arrow", [0.5, -0.5, 0.0], [0.5, 0.1, 0.0], {"buff": 0}]]
CURVED = [["new", "ar", "Arrow", [-1.0, 0.0, 0.0], [1.0, 0.0, 0.0], {"path_arc": 1.6}]]
DOUBLE = [["new", "ar", "DoubleArrow", [-1.5, 0.5, 0.0], [1.0, -0.5, 0.0]]]
SHORT_DOUBLE = [["new", "ar", "DoubleArrow", [-0.3, 0.2, 0.0], [0.4, 0.2, 0.0], {"buff": 0}]]
LINEAR = [["new", "lin", "rate_linear"]]
YELLOW = {"color": "#FFFF00"}


def case(name, cls, *args, frames=30, steps=SLANTED, add=False, **kw):
    kw.setdefault("run_time", frames / 30)
    add = ["ar"] if add is True else list(add or [])
    return dict(name=name, frames=frames, play="go", watch=["ar"], add=add,
                steps=steps + [["new", "go", cls, "$ar", *args, kw]])


CASES = [
    case("GrowFromCenter of an arrow by its defaults", "GrowFromCenter"),
    # Linear over 30 frames: frame 15 is progress 0.5, where the tip's scale passes through 0.
    case("GrowFromCenter of an arrow pointing right, linear: the tip's half turn", "GrowFromCenter",
         steps=RIGHTWARD + LINEAR, rate_func="$lin"),
    case("GrowFromCenter of a short arrow, from a point colour", "GrowFromCenter", steps=SHORT, point_color=YELLOW),
    case("GrowFromCenter of an arrow under a lag, linear", "GrowFromCenter", steps=SLANTED + LINEAR,
         rate_func="$lin", lag_ratio=0.5),
    case("GrowFromEdge of an arrow from the bottom", "GrowFromEdge", [0.0, -1.0, 0.0]),
    case("GrowFromEdge of an arrow from a corner, linear", "GrowFromEdge", [1.0, 1.0, 0.0], steps=SLANTED + LINEAR,
         rate_func="$lin"),
    case("GrowFromPoint of an arrow from a point", "GrowFromPoint", [-2.0, 1.5, 0.0], frames=15),
    case("Indicate of an arrow by its defaults", "Indicate", add=True),
    case("Indicate of a short arrow: its stroke follows its length", "Indicate", steps=SHORT, add=True,
         scale_factor=1.5),
    case("Indicate of an arrow shrunk, under a lag", "Indicate", add=True, scale_factor=0.5, lag_ratio=0.3),
    case("Indicate of a double arrow by its defaults", "Indicate", steps=DOUBLE, add=True),
    case("Indicate of a short double arrow, shrunk, linear", "Indicate", steps=SHORT_DOUBLE + LINEAR, add=True,
         scale_factor=0.6, rate_func="$lin"),
    # Moved before the animation: Manim's steps make the end state of the animation that
    # moves it on Palladion's side (`test_arrow_scale`'s `BEFORE`), and its copy is scaled
    # about the arrow as it then stands.
    case("Indicate of an arrow moved up before it", "Indicate",
         steps=SLANTED + [["do", "ar", "shift", [[0.0, 1.0, 0.0]]]], add=True),
    case("GrowFromCenter of an arrow turned before it", "GrowFromCenter",
         steps=RIGHTWARD + [["do", "ar", "rotate", [0.7]]], add=True),
    case("GrowFromEdge of an arrow turned and moved before it, linear", "GrowFromEdge", [1.0, 0.0, 0.0],
         steps=SLANTED + LINEAR + [["do", "ar", "rotate", [-0.4]], ["do", "ar", "shift", [[0.5, -0.5, 0.0]]]],
         add=True, rate_func="$lin"),
    # A group holding a short arrow scaled before: the tips grow with it (the group's own
    # `scale`), and the copy's stroke is set from the line's length as it then is.
    case("Indicate of a short arrow its group scaled before it", "Indicate",
         steps=SHORT + [["new", "g", "VGroup", "$ar"], ["do", "g", "scale", [1.2]]], add=True),
    case("Indicate of an arrow its stroke narrowed before it", "Indicate",
         steps=SLANTED + [["do", "ar", "set_stroke", [], {"width": 2, "family": False}]], add=True),
    # Drawn inside a rigid owner placed, turned and scaled (`Owned`: Manim's VGroup).
    case("Indicate of an arrow in a placed owner, under a lag", "Indicate",
         steps=SLANTED + [["new", "o", "Owned", "$ar"], ["do", "o", "rotate", [0.4]], ["do", "o", "scale", [0.8]],
                          ["do", "o", "shift", [[0.5, -1.0, 0.0]]]], add=["o"], lag_ratio=0.2),
    # A curved line's box centre, which Manim's `scale` scales about, is no fixed point of
    # the line under a turn: Indicate scales about the box of the line as it then stands.
    case("Indicate of a curved arrow turned before it", "Indicate",
         steps=CURVED + [["do", "ar", "rotate", [0.7]]], add=True),
    # By 0 the copy's line is a point and its tip points at angle π, whatever the turn.
    case("Indicate by 0 of an arrow turned before it", "Indicate", steps=RIGHTWARD + [["do", "ar", "rotate", [0.7]]],
         add=True, scale_factor=0),
    case("Indicate by 0 of a curved arrow turned before it", "Indicate",
         steps=CURVED + [["do", "ar", "rotate", [0.7]]], add=True, scale_factor=0),
    # By 1 Manim's `scale` moves no point and still sets the line's stroke from its length.
    case("Indicate by 1 of an arrow its stroke narrowed before it", "Indicate",
         steps=SLANTED + [["do", "ar", "set_stroke", [], {"width": 2, "family": False}]], add=True, scale_factor=1),
    case("GrowFromPoint of an arrow from a point off its plane", "GrowFromPoint", [0.5, -0.5, 2.0], frames=15),
    # A curved line in a turned, scaled and moved owner: its box is bounded by its anchors.
    case("Indicate of a curved arrow in a placed owner", "Indicate",
         steps=CURVED + [["new", "o", "Owned", "$ar"], ["do", "o", "rotate", [0.12]], ["do", "o", "scale", [1.3]],
                         ["do", "o", "shift", [[0.0, 1.0, 0.0]]]], add=["o"]),
    case("Indicate by 0 of a curved arrow in a placed owner", "Indicate",
         steps=CURVED + [["new", "o", "Owned", "$ar"], ["do", "o", "rotate", [0.12]], ["do", "o", "scale", [1.3]],
                         ["do", "o", "shift", [[0.0, 1.0, 0.0]]]], add=["o"], scale_factor=0),
    # A tip not where `add_tip` puts it: Manim's `scale(1)` pops it and puts it back,
    # pulling the line's end to its base.
    case("Indicate by 1 of an arrow whose tip was scaled", "Indicate",
         steps=[["new", "ar", "Arrow", [-1.0, 0.0, 0.0], [1.0, 0.0, 0.0], {"buff": 0}],
                ["let", "t", "ar", "get_tip", []], ["do", "t", "scale", [2]]], add=True, scale_factor=1),
    case("GrowFromCenter of an arrow in a placed owner", "GrowFromCenter",
         steps=RIGHTWARD + [["new", "o", "Owned", "$ar"], ["do", "o", "rotate", [-0.6]], ["do", "o", "scale", [1.3]],
                            ["do", "o", "shift", [[-0.5, 0.5, 0.0]]]], add=["o"]),
]

if __name__ == "__main__":
    generate("v5_arrow_scale", CASES, __file__)
