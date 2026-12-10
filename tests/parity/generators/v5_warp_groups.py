"""Golden: Manim CE 0.20.1's warps as members of a `LaggedStart`, frame by frame (C3 V5,
M4; the runner and the golden's fields are `_v5.py`'s, the functions `_v5_warps.py`'s).

Manim's group begins every member as it begins (`AnimationGroup.begin`): each member's
`begin` copies its subject's points then and applies its map at progress 0. It then
steps each member at the group's frames with the member's progress clamped to [0, 1]
(`AnimationGroup.interpolate`). A lag of 0.25 of a 1 s member starts members 7.5 frames
apart at 30 fps, between two frames; the `Homotopy` members' map at progress 0 is not the
identity, so a delayed member shows it from the group's first frame. `PhaseFlow` takes one
Euler step per group frame from the member's clamped progress there: a partial first
step for a member that starts between frames, and in a group played longer than its
members more, smaller steps.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_warp_groups.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_warps import namespace as warps  # noqa: E402

THREE = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[0.0, -0.5, 0.0]]],
         ["new", "c", "Triangle"], ["do", "c", "shift", [[2.0, 0.25, 0.0]]],
         ["new", "s", "VGroup", "$a", "$b", "$c"]]
ONE = {"run_time": 1}


def group(name, cls, fn, lag_ratio=0.25):
    members = [["new", f"f{i}", cls, "$h", f"${m}", ONE] for i, m in enumerate("abc")]
    return dict(name=name, frames=45, play="f", watch=["s"], add=["s"], extra=warps(),
                steps=THREE + [["new", "h", fn]] + members
                + [["new", "f", "LaggedStart", "$f0", "$f1", "$f2", {"lag_ratio": lag_ratio}]])


CASES = [
    group("LaggedStart of three Homotopy, not the identity at 0, starts between frames", "Homotopy", "fn_offset"),
    group("LaggedStart of three ApplyPointwiseFunction, starts between frames", "ApplyPointwiseFunction",
          "fn_bend"),
    # PhaseFlow steps at the group's frames: a partial first step for a member that starts
    # between two, and more, smaller steps in a group that plays its members longer.
    group("LaggedStart of three PhaseFlow, starts between frames", "PhaseFlow", "fn_current"),
    dict(name="AnimationGroup of two PhaseFlow played over 2 s", frames=60, play="f", watch=["s"], add=["s"],
         extra=warps(), steps=THREE + [["new", "h", "fn_current"], ["new", "f0", "PhaseFlow", "$h", "$a", ONE],
                                       ["new", "f1", "PhaseFlow", "$h", "$b", ONE],
                                       ["new", "f", "AnimationGroup", "$f0", "$f1", {"run_time": 2}]]),
]

if __name__ == "__main__":
    generate("v5_warp_groups", CASES, __file__)
