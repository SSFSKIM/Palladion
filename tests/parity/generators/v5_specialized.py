"""Golden: Manim CE 0.20.1's `Broadcast`, frame by frame (C3 V5; the runner and the
golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_specialized.py

The copies `Broadcast` makes are watched through its members (`f.animations.<i>.mobject`).
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import BLUE, case, rate  # noqa: E402

# No fill: the copies' strokes fade. A fill: their opacity, fill and stroke.
RING = [["new", "s", "Square", {"side_length": 2.0}], ["do", "s", "shift", [[2.0, 1.0, 0.0]]]]
DISC = [["new", "s", "Square", {"side_length": 1.5, "fill_opacity": 0.6}], ["do", "s", "set_fill", [BLUE]],
        ["do", "s", "shift", [[-1.0, 0.5, 0.0]]]]


# A vertical line has no width: Manim's resize to `initial_width` leaves it as it is.
STICK = [["new", "s", "Line", [0.0, -1.0, 0.0], [0.0, 1.0, 0.0]], ["do", "s", "shift", [[1.0, 0.5, 0.0]]]]


def copies(n: int) -> list:
    return [f"f.animations.{i}.mobject" for i in range(n)]


CASES = [
    case("Broadcast by its defaults, of a shape with no fill", 90, RING, ["new", "f", "Broadcast", "$s"], copies(5)),
    case("Broadcast of a filled shape from a focal point, kept at the end, with its parameters", 60, DISC
         + rate("smooth"),
         ["new", "f", "Broadcast", "$s", {"focal_point": [1.0, -1.0, 0.0], "n_mobs": 3, "initial_opacity": 0.8,
                                          "final_opacity": 0.2, "initial_width": 0.5, "remover": False,
                                          "lag_ratio": 0.3, "run_time": 2, "rate_func": "$smooth"}], copies(3)),
    case("Broadcast of a vertical line: no width to shrink from", 30, STICK,
         ["new", "f", "Broadcast", "$s", {"n_mobs": 2, "run_time": 1}], copies(2)),
    case("Broadcast of a vertical line from a width", 30, STICK,
         ["new", "f", "Broadcast", "$s", {"n_mobs": 2, "run_time": 1, "initial_width": 0.5}], copies(2)),
]

if __name__ == "__main__":
    generate("v5_specialized", CASES, __file__)
