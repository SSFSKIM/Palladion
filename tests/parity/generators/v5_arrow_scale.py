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
DOUBLE = [["new", "ar", "DoubleArrow", [-1.5, 0.5, 0.0], [1.0, -0.5, 0.0]]]
SHORT_DOUBLE = [["new", "ar", "DoubleArrow", [-0.3, 0.2, 0.0], [0.4, 0.2, 0.0], {"buff": 0}]]
LINEAR = [["new", "lin", "rate_linear"]]
YELLOW = {"color": "#FFFF00"}


def case(name, cls, *args, frames=30, steps=SLANTED, add=False, **kw):
    kw.setdefault("run_time", frames / 30)
    return dict(name=name, frames=frames, play="go", watch=["ar"], add=["ar"] if add else [],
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
]

if __name__ == "__main__":
    generate("v5_arrow_scale", CASES, __file__)
