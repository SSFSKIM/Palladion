"""Golden: a follower of Manim CE 0.20.1's `ReplacementTransform`'s source, frame by frame
(C3 V5 M3; the runner and the golden's fields are `_v5.py`'s): Manim's source is the
object that morphs, so an updater placing a dot next to it reads each in-between; here
the follower reads the animation's `morph` handle instead.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_follow.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5 import generate  # noqa: E402


def follow(dot, f):
    """The dot follows what `f` draws: Manim's source, which morphs in place."""
    dot.add_updater(lambda m: m.next_to(f.mobject, manim.UP))
    return dot


SHAPES = [["new", "a", "Square", {"side_length": 1.5}], ["do", "a", "shift", [[-1.5, -0.5, 0.0]]],
          ["new", "b", "Triangle"], ["do", "b", "scale", [1.4]], ["do", "b", "shift", [[1.5, 0.0, 0.0]]],
          ["new", "dot", "Dot"]]
FAMILY = [["new", "s0", "Square", {"side_length": 1.0}], ["do", "s0", "shift", [[-2.0, 0.0, 0.0]]],
          ["new", "s1", "Circle", {"radius": 0.3}], ["do", "s1", "shift", [[-1.0, -1.0, 0.0]]],
          ["new", "a", "VGroup", "$s0", "$s1"],
          ["new", "t0", "Circle", {"radius": 1.0}], ["do", "t0", "shift", [[1.5, 1.0, 0.0]]],
          ["new", "t1", "Triangle"], ["do", "t1", "shift", [[2.0, -1.5, 0.0]]],
          ["new", "t2", "Square", {"side_length": 0.5}], ["do", "t2", "shift", [[0.0, 2.5, 0.0]]],
          ["new", "b", "VGroup", "$t0", "$t1", "$t2"], ["new", "dot", "Dot"]]


def morph_beside_a_move(a, b):
    """The morph played with a move of its target: Manim copies the target at `begin`."""
    return manim.AnimationGroup(manim.ReplacementTransform(a, b, run_time=0.5),
                                b.animate(run_time=0.5).shift(manim.RIGHT))


def follow_source(dot, a):
    dot.add_updater(lambda m: m.next_to(a, manim.UP))
    return dot


def case(name, steps, kwargs):
    return dict(name=name, frames=15, play="f", watch=["dot"], add=["a", "dot"], extra={"follow": follow},
                steps=steps + [["new", "f", "ReplacementTransform", "$a", "$b", {"run_time": 0.5, **kwargs}],
                               ["new", "_", "follow", "$dot", "$f"]])


CASES = [
    case("a dot next to a square morphing into a triangle", SHAPES, {}),
    case("a dot next to a family morphing along an arc", FAMILY, {"path_arc": 1.0}),
    # A rate that ends where it began: after the end the morph holds the rate's final
    # value (the source's shape), as Manim's source does after `finish()`.
    case("there and back: a dot next to the morph, before, during and after it",
         SHAPES + [["new", "there_and_back", "rate_there_and_back"]], {"rate_func": "$there_and_back"}),
    # Both named differences at once: the target moves beside the morph (Manim heads for
    # where it stood at the start) and a dot follows the source (Manim's morphs).
    dict(name="a follower of the source, and the target moved beside the morph", frames=15, play="f",
         watch=["a", "dot"], add=["a", "dot"],
         extra={"morph_beside_a_move": morph_beside_a_move, "follow_source": follow_source},
         steps=SHAPES + [["new", "f", "morph_beside_a_move", "$a", "$b"], ["new", "_", "follow_source", "$dot", "$a"]]),
]

if __name__ == "__main__":
    generate("v5_transform_follow", CASES, __file__)
