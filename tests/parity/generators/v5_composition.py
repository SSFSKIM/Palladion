"""Golden: what Manim CE 0.20.1's groups (`animation/composition.py`) leave to their frame
sampling, frame by frame (C3 V5; AD5; the runner and the golden's fields are `_v5.py`'s):
a group rate function that turns back or stops short of a member, and a `Succession`
whose lag ratio is not 1. `test_composition.py` registers what the kernel builds for
each beside these frames.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_composition.py

A program's `rate_not_quite_there()` is Manim's `not_quite_there`, a rate function
factory (`rate_functions.py`), as the test's side names it.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5 import generate  # noqa: E402

EXTRA = {"rate_not_quite_there": lambda: manim.rate_functions.not_quite_there}

# Three members on different objects, half a second each: a recorded move of `a`, a turn
# of `b`, a recorded move of `c`.
OBJECTS = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}],
           ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
           ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
           ["new", "c", "Square", {"side_length": 0.5}], ["do", "c", "shift", [[0.0, 2.0, 0.0]]]]
MEMBERS = OBJECTS + [["let", "ab", "a", "animate", [], {"run_time": 0.5}],
                     ["let", "ma", "ab", "shift", [[1.0, 1.0, 0.0]]],
                     ["new", "rb", "Rotate", "$b", {"angle": 1.0, "run_time": 0.5}],
                     ["let", "cb", "c", "animate", [], {"run_time": 0.5}], ["let", "mc", "cb", "shift", [[0.0, -1.5, 0.0]]]]
THERE_AND_BACK = [["new", "tb", "rate_there_and_back"]]
HALF = [["new", "nq", "rate_not_quite_there"], ["new", "lin", "rate_linear"],
        ["let", "half", "nq", "__call__", ["$lin", 0.5]]]
WATCH = ["a", "b", "c"]


def case(name, frames, steps):
    return dict(name=name, frames=frames, play="g", watch=WATCH, add=WATCH, steps=MEMBERS + steps, extra=EXTRA)


CASES = [
    case("AnimationGroup under a lag whose rate function turns back", 30,
         THERE_AND_BACK + [["new", "g", "AnimationGroup", "$ma", "$rb", "$mc",
                            {"lag_ratio": 0.5, "rate_func": "$tb"}]]),
    case("AnimationGroup whose rate function stops short of a member", 45,
         HALF + [["new", "g", "AnimationGroup", "$ma", "$rb", "$mc", {"lag_ratio": 1, "rate_func": "$half"}]]),
    case("Succession whose rate function turns back", 45,
         THERE_AND_BACK + [["new", "g", "Succession", "$ma", "$rb", "$mc", {"rate_func": "$tb"}]]),
    case("Succession whose rate function stops short of a member", 45,
         HALF + [["new", "g", "Succession", "$ma", "$rb", "$mc", {"rate_func": "$half"}]]),
    case("Succession with a lag ratio of one half", 30,
         [["new", "g", "Succession", "$ma", "$rb", "$mc", {"lag_ratio": 0.5}]]),
    # Presence is recorded per frame: `c` comes on screen when its FadeIn starts, at the
    # hand-off, not with the group.
    dict(name="Succession whose second member introduces its subject at the hand-off", frames=30, play="g",
         watch=WATCH, add=["a", "b"], extra=EXTRA,
         steps=MEMBERS + [["new", "fc", "FadeIn", "$c", {"run_time": 0.5}], ["new", "g", "Succession", "$ma", "$fc"]]),
]

if __name__ == "__main__":
    generate("v5_composition", CASES, __file__)
