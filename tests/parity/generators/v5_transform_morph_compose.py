"""Golden: Manim CE 0.20.1's `ReplacementTransform` composed and in what it reads, frame
by frame (C3 V5's morph pilot, its review; the runner and the golden's fields are
`_v5.py`'s): a chain of two morphs as two plays and as a `Succession`, two morphs in one
`AnimationGroup`, a translucent source, and a target that moves while the morph plays.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_morph_compose.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5 import generate  # noqa: E402

BLUE, YELLOW = {"color": "#58C4DD"}, {"color": "#FFFF00"}
A = [["new", "a", "Square", {"side_length": 1.5}], ["do", "a", "shift", [[-1.5, 0.0, 0.0]]]]
B = [["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[0.0, 0.5, 0.0]]]]
C = [["new", "c", "Triangle"], ["do", "c", "shift", [[1.5, -0.5, 0.0]]]]
D = [["new", "d", "Circle", {"radius": 0.4}], ["do", "d", "shift", [[1.5, 1.5, 0.0]]]]
HALF = {"run_time": 0.5}
# A filled source, half faded (Manim's fade is the paint's alpha; here it is the node's opacity).
FILLED = [["new", "a", "Square", {"side_length": 1.5, "fill_opacity": 1.0}], ["do", "a", "set_fill", [BLUE]],
          ["do", "a", "shift", [[-1.5, 0.0, 0.0]]], ["do", "a", "set_opacity", [0.5]]]
TARGET_FULL = [["new", "b", "Circle", {"radius": 0.75, "fill_opacity": 1.0}], ["do", "b", "set_fill", [YELLOW]],
               ["do", "b", "shift", [[0.0, 0.5, 0.0]]]]
TARGET_HALF_FILL = [["new", "b", "Circle", {"radius": 0.75, "fill_opacity": 0.5}], ["do", "b", "set_fill", [YELLOW]],
                    ["do", "b", "shift", [[0.0, 0.5, 0.0]]]]


def morph_beside_a_move(a, b):
    """The morph played with a move of its target: Manim copies the target at `begin`."""
    return manim.AnimationGroup(manim.ReplacementTransform(a, b, run_time=0.5),
                                b.animate(run_time=0.5).shift(manim.RIGHT))


def rt(name, src, dst, kwargs=None):
    return ["new", name, "ReplacementTransform", f"${src}", f"${dst}", kwargs or HALF]


CASES = [
    dict(name="a chain, first play: a square into a circle", frames=15, play="f", watch=["a", "b"], add=["a"],
         steps=A + B + [rt("f", "a", "b")]),
    dict(name="a chain, second play: the circle into a triangle", frames=15, play="f", watch=["b", "c"], add=["b"],
         steps=B + C + [rt("f", "b", "c")]),
    dict(name="a chain as a Succession", frames=30, play="f", watch=["a", "b", "c"], add=["a"],
         steps=A + B + C + [rt("r1", "a", "b"), rt("r2", "b", "c"), ["new", "f", "Succession", "$r1", "$r2", {}]]),
    dict(name="two morphs in one AnimationGroup", frames=15, play="f", watch=["a", "b", "c", "d"], add=["a", "c"],
         steps=A + B + C + D + [rt("r1", "a", "b"), rt("r2", "c", "d"),
                                ["new", "f", "AnimationGroup", "$r1", "$r2", {}]]),
    dict(name="a source at half opacity", frames=15, play="f", watch=["a", "b"], add=["a"],
         steps=FILLED + TARGET_FULL + [rt("f", "a", "b")]),
    dict(name="a source at half opacity into a target at half fill", frames=15, play="f", watch=["a", "b"],
         add=["a"], steps=FILLED + TARGET_HALF_FILL + [rt("f", "a", "b")]),
    dict(name="the target moved beside the morph", frames=15, play="f", watch=["a", "b"], add=["a"],
         extra={"morph_beside_a_move": morph_beside_a_move},
         steps=A + B + [["new", "f", "morph_beside_a_move", "$a", "$b"]]),
]

if __name__ == "__main__":
    generate("v5_transform_morph_compose", CASES, __file__)
