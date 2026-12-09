"""Golden: Manim CE 0.20.1's `Add` (`animation/animation.py`), frame by frame (C3 V5;
the runner and the golden's fields are `_v5.py`'s): an introducer that changes nothing.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_animation.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

SQUARE = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 0.5}], ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
PAIR = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]]]

CASES = [
    dict(name="Add by its defaults: at an instant", frames=0, play="anim", watch=["sq"],
         steps=SQUARE + [["new", "anim", "Add", "$sq"]]),
    dict(name="Add of two mobjects: one collection", frames=0, play="anim", watch=["a", "b"],
         steps=PAIR + [["new", "anim", "Add", "$a", "$b"]]),
    dict(name="Add with a run time: on screen from its start, then held", frames=15, play="anim", watch=["sq"],
         steps=SQUARE + [["new", "anim", "Add", "$sq", {"run_time": 0.5}]]),
]

if __name__ == "__main__":
    generate("v5_animation", CASES, __file__)
