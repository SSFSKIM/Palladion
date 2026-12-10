"""Golden: Manim CE 0.20.1's `PhaseFlow`, frame by frame (C3 V5, M4; the runner and the
golden's fields are `_v5.py`'s, the velocity fields `_v5_warps.py`'s).

`PhaseFlow` moves every point one Euler step per frame, `p + dt * function(p)` with
`dt = virtual_time * (rate(alpha) - rate(alpha_prev))`, through `VMobject.apply_function`
(handles carried at each step): its frames depend on the frame rate, 30 fps here.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_movement_phaseflow.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import rate  # noqa: E402
from _v5_warps import namespace  # noqa: E402

SQUARE = [["new", "s", "Square", {"side_length": 1.5}], ["do", "s", "shift", [[0.5, 0.25, 0.0]]]]
CIRCLE = [["new", "s", "Circle", {"radius": 1.0}], ["do", "s", "shift", [[-0.5, 0.5, 0.0]]]]
GROUP = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-1.5, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.0, -0.5, 0.0]]],
         ["new", "s", "VGroup", "$a", "$b"]]


def case(name, frames, steps, kwargs=None):
    return dict(name=name, frames=frames, play="f", watch=["s"], add=["s"], extra=namespace(),
                steps=steps + [["new", "v", "fn_current"], ["new", "f", "PhaseFlow", "$v", "$s", kwargs or {}]])


CASES = [
    case("by the defaults: a square, one second, linear, virtual time 1", 30, SQUARE),
    case("a circle for five seconds", 150, CIRCLE, {"run_time": 5}),
    case("smooth, virtual time 2", 30, CIRCLE + rate("smooth"), {"rate_func": "$smooth", "virtual_time": 2}),
    case("there and back: the steps turn back", 30, SQUARE + rate("there_and_back"),
         {"rate_func": "$there_and_back", "virtual_time": 1.5}),
    case("a group: one flow over its members, its lag unused", 30, GROUP, {"lag_ratio": 0.5}),
]

if __name__ == "__main__":
    generate("v5_movement_phaseflow", CASES, __file__)
