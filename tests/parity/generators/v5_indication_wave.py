"""Golden: Manim CE 0.20.1's `ApplyWave`, frame by frame (C3 V5, M4; the runner and the
golden's fields are `_v5.py`'s).

`ApplyWave` is a `Homotopy` whose function nudges each point along `direction` by a wave
that runs across the subject's width: the width is the subject's left and right as its
constructor reads them, the wave's shape `wave_func` over `ripples` ripples.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_indication_wave.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import rate  # noqa: E402

SQUARE = [["new", "s", "Square", {"side_length": 1.5, "fill_opacity": 0.5}], ["do", "s", "shift", [[0.5, 0.25, 0.0]]]]
# A wide subject, many curves: the wave shows across it.
WIDE = [["new", "s", "Rectangle", {"width": 4.0, "height": 1.0}], ["do", "s", "insert_n_curves", [12]],
        ["do", "s", "shift", [[-0.5, 0.5, 0.0]]]]
GROUP = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-1.5, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.0, -0.5, 0.0]]],
         ["new", "s", "VGroup", "$a", "$b"]]


def case(name, frames, steps, kwargs=None):
    return dict(name=name, frames=frames, play="f", watch=["s"], add=["s"],
                steps=steps + [["new", "f", "ApplyWave", "$s", kwargs or {}]])


CASES = [
    case("by the defaults: up, 0.2, smooth, one ripple, two seconds", 60, SQUARE),
    case("a wide rectangle by the defaults", 60, WIDE),
    case("to the right, a short wave of 0.3", 30, WIDE,
         {"direction": [1.0, 0.0, 0.0], "time_width": 0.5, "amplitude": 0.3, "run_time": 1}),
    case("four ripples, linear", 30, WIDE + rate("linear"), {"ripples": 4, "rate_func": "$linear", "run_time": 1}),
    case("three ripples along a slanted direction", 30, WIDE, {"ripples": 3, "direction": [1.0, 2.0, 0.0],
                                                               "run_time": 1}),
    case("two ripples, a wave of there_and_back", 30, WIDE + rate("there_and_back"),
         {"ripples": 2, "wave_func": "$there_and_back", "time_width": 2, "run_time": 1}),
    case("a group, one width across its members, under a lag", 30, GROUP, {"lag_ratio": 0.3, "run_time": 1}),
]

if __name__ == "__main__":
    generate("v5_indication_wave", CASES, __file__)
