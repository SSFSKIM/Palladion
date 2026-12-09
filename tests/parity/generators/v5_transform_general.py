"""Golden: Manim CE 0.20.1's `ApplyMethod`, `MoveToTarget` and `ApplyFunction`, frame by
frame (C3 V5 M3; the runner and the golden's fields are `_v5.py`'s): the general rows of
the transform family, whose idiom names `mob.animate.<...>` as the form, played here so
the test can show that form gives the same frames.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_general.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5 import generate  # noqa: E402

SQUARE = [["new", "sq", "Square", {"side_length": 1.2, "fill_opacity": 0.5}], ["do", "sq", "shift", [[-1.0, 0.5, 0.0]]]]


def apply_method(sq):
    return manim.ApplyMethod(sq.shift, [1.5, -1.0, 0.0])


def move_to_target(sq):
    sq.generate_target()
    sq.target.shift([1.0, 1.0, 0.0]).scale(0.5).set_color(manim.ManimColor("#FC6255"))
    return manim.MoveToTarget(sq)


def apply_function(sq):
    return manim.ApplyFunction(lambda m: m.scale(1.5).shift([0.5, -0.5, 0.0]).set_fill(opacity=1.0), sq)


EXTRA = {"apply_method": apply_method, "move_to_target": move_to_target, "apply_function": apply_function}
CASES = [dict(name=name, frames=30, play="f", watch=["sq"], add=["sq"], extra=EXTRA,
              steps=SQUARE + [["new", "f", name, "$sq"]]) for name in EXTRA]
# Restore: the state saved, the square edited, then morphed back (the form here is a copy
# taken before the edits and ReplacementTransform(sq, saved)).
CASES.append(dict(name="Restore", frames=30, play="f", watch=["sq"], add=["sq"],
                  steps=SQUARE + [["do", "sq", "save_state", []], ["do", "sq", "shift", [[1.5, -1.0, 0.0]]],
                                  ["do", "sq", "scale", [0.5]], ["do", "sq", "set_color", [{"color": "#FC6255"}]],
                                  ["new", "f", "Restore", "$sq"]]))

if __name__ == "__main__":
    generate("v5_transform_general", CASES, __file__)
