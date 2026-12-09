"""Golden: Manim CE 0.20.1's animations of a member of a group that is placed, scaled and
turned before the play, frame by frame (C3 V5; the runner and the golden's fields are
`_v5.py`'s). On Palladion's side the group is an owner (`Owned`, `golden.py`): its
members are drawn in its node's coordinates, so each animation of a member goes through
the owner's transform; on Manim's it is a `VGroup` whose edits moved the members' points.
One case per kind an animation does to a member: a recorded move, scale and turn, a
direct move and turn, paint, a reveal, and a frame or flash made around the member.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_owned.py

The mobjects an animation makes itself are watched through it, as in
`v5_indication_flash.py` and `v5_specialized.py`.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import BLUE, RED, case, rate  # noqa: E402

# Two members, `g` the collection of them, `box` the owner holding it: scaled, turned and
# moved, so the owner's transform is no rotation-free identity.
OWNED = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 0.5, "stroke_width": 6}],
         ["do", "a", "set_fill", [BLUE]], ["do", "a", "set_stroke", [RED]], ["do", "a", "shift", [[1.0, 0.5, 0.0]]],
         ["new", "b", "Triangle"], ["do", "b", "shift", [[-1.5, -0.5, 0.0]]],
         ["new", "g", "VGroup", "$a", "$b"],
         ["new", "box", "Owned", "$g"],
         ["do", "box", "scale", [1.5]], ["do", "box", "rotate", [0.4]], ["do", "box", "shift", [[-0.5, 0.25, 0.0]]]]
BOTH = ["a", "b"]
ON = ["box"]
FRAME = ["f.animations.0.mobject"]

CASES = [
    # Recorded (`.animate`'s lowering of a member through its owner's frame).
    case("ScaleInPlace of a member", 15, OWNED, ["new", "f", "ScaleInPlace", "$a", 1.5, {"run_time": 0.5}], BOTH,
         add=ON),
    case("FadeOut of a member, shifted and scaled", 15, OWNED,
         ["new", "f", "FadeOut", "$a", {"shift": [0.0, 1.0, 0.0], "scale": 0.5, "run_time": 0.5}], BOTH, add=ON),
    case("GrowFromCenter of a member", 15, OWNED, ["new", "f", "GrowFromCenter", "$a", {"run_time": 0.5}], BOTH,
         add=ON),
    case("Rotate of a member about its centre", 15, OWNED, ["new", "f", "Rotate", "$a", 1.0, {"run_time": 0.5}],
         BOTH, add=ON),
    case("Rotate of the collection of both members, about one point, under a lag", 15, OWNED + rate("linear"),
         ["new", "f", "Rotate", "$g", 2.0, {"about_point": [0.5, -1.0, 0.0], "lag_ratio": 0.5,
                                           "rate_func": "$linear", "run_time": 0.5}], BOTH, add=ON),
    case("FadeToColor of a member", 15, OWNED, ["new", "f", "FadeToColor", "$a", {"color": "#FFFF00",
                                                                                 "run_time": 0.5}], BOTH, add=ON),
    case("Indicate of a member", 15, OWNED, ["new", "f", "Indicate", "$b", {"run_time": 0.5}], BOTH, add=ON),
    # Direct (`_direct.Frame`: the owner's frame read as the lowering reads it).
    case("Swap of two members along an arc", 15, OWNED, ["new", "f", "Swap", "$a", "$b", {"run_time": 0.5}], BOTH,
         add=ON),
    case("CyclicReplace of two members along a straight path", 15, OWNED,
         ["new", "f", "CyclicReplace", "$a", "$b", {"path_arc": 0.005, "run_time": 0.5}], BOTH, add=ON),
    case("Wiggle of a member", 30, OWNED,
         ["new", "f", "Wiggle", "$a", {"scale_value": 1.5, "rotation_angle": 0.3, "n_wiggles": 2, "run_time": 1}],
         BOTH, add=ON),
    case("Wiggle of a member about points given", 15, OWNED,
         ["new", "f", "Wiggle", "$b", {"scale_about_point": [0.0, 1.0, 0.0], "rotate_about_point": [-1.0, 0.0, 0.0],
                                       "rotation_angle": 0.3, "run_time": 0.5}], BOTH, add=ON),
    case("SpinInFromNothing of a member", 15, OWNED,
         ["new", "f", "SpinInFromNothing", "$a", {"angle": 2.0, "run_time": 0.5}], BOTH, add=ON),
    case("SpiralIn of the collection of both members", 15, OWNED,
         ["new", "f", "SpiralIn", "$g", {"scale_factor": 2.0, "run_time": 0.5}], BOTH, add=ON),
    # A reveal: the member's own trim.
    case("Create of a member", 15, OWNED, ["new", "f", "Create", "$a", {"run_time": 0.5}], BOTH, add=ON),
    # What an animation makes around a member, read from it when it starts.
    case("Circumscribe of a member", 15, OWNED, ["new", "f", "Circumscribe", "$a", {"fade_out": True,
                                                                                  "run_time": 0.5}],
         FRAME + BOTH, add=ON),
    case("Flash about a member", 15, OWNED, ["new", "f", "Flash", "$a", {"num_lines": 4, "run_time": 0.5}],
         ["f.lines"], add=ON),
    case("FocusOn a member", 15, OWNED, ["new", "f", "FocusOn", "$a", {"run_time": 0.5}], ["f.mobject"], add=ON),
    case("Broadcast of a member", 15, OWNED, ["new", "f", "Broadcast", "$a", {"n_mobs": 2, "run_time": 0.5}],
         ["f.animations.0.mobject", "f.animations.1.mobject"], add=ON),
]

if __name__ == "__main__":
    generate("v5_owned", CASES, __file__)
