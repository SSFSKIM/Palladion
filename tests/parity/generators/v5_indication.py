"""Golden: Manim CE 0.20.1's indications that change properties, frame by frame:
`FocusOn`, `Indicate`, `Wiggle`, `Blink` (C3 V5; the runner and the golden's fields are
`_v5.py`'s). The passing flashes and `Circumscribe` are `v5_indication_flash.py`'s;
`ApplyWave` is a warp (M4).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_indication.py

`FocusOn`'s dot, which the animation makes itself, is watched through it (`f.mobject`).
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import BLUE, DOT, PAIR, RED, SQUARE, case, rate  # noqa: E402

CASES = [
    # FocusOn: its own dot, shrinking from a disc that covers the frame onto a point.
    case("FocusOn a point, by its defaults", 60, [], ["new", "f", "FocusOn", [1.0, -0.5, 0.0]], ["f.mobject"]),
    case("FocusOn a mobject (its centre, followed while it plays), in a colour, at an opacity, in one second", 30,
         DOT, ["new", "f", "FocusOn", "$d", {"opacity": 0.5, "color": BLUE, "run_time": 1}], ["f.mobject"], add=["d"]),
    # Indicate: a Transform to a scaled, recoloured copy, there and back.
    case("Indicate by its defaults", 30, SQUARE, ["new", "f", "Indicate", "$sq"], ["sq"], add=["sq"]),
    case("Indicate a member of a group at the scene's root", 30, PAIR,
         ["new", "f", "Indicate", "$a", {"scale_factor": 1.5, "color": RED}], ["g"], add=["g"]),
    case("Indicate a group under a lag, linear", 45, PAIR + rate("linear"),
         ["new", "f", "Indicate", "$g", {"scale_factor": 0.8, "color": BLUE, "lag_ratio": 0.5, "rate_func": "$linear",
                                         "run_time": 1.5}], ["g"], add=["g"]),
    # Wiggle: a scale there and back and a turn by `wiggle`, about points.
    case("Wiggle by its defaults", 60, SQUARE, ["new", "f", "Wiggle", "$sq"], ["sq"], add=["sq"]),
    case("Wiggle scaling about a point and turning about the centre that scale leaves", 30, SQUARE,
         ["new", "f", "Wiggle", "$sq", {"scale_value": 1.5, "rotation_angle": 0.3, "n_wiggles": 3,
                                        "scale_about_point": [2.0, 1.0, 0.0], "run_time": 1}], ["sq"], add=["sq"]),
    case("Wiggle a group about two points given, under a lag", 45, PAIR,
         ["new", "f", "Wiggle", "$g", {"scale_about_point": [0.0, 0.0, 0.0], "rotate_about_point": [1.0, -1.0, 0.0],
                                       "rotation_angle": 0.2, "lag_ratio": 0.3, "run_time": 1.5}], ["g"], add=["g"]),
    case("Wiggle a member of a group at the scene's root", 30, PAIR,
         ["new", "f", "Wiggle", "$b", {"rotation_angle": 0.25, "run_time": 1}], ["g"], add=["g"]),
    # Blink: opacity set outright, on and off (Manim's set_opacity: fill and stroke both).
    case("Blink by its defaults, of a shape with no fill", 45, [
        ["new", "c", "Circle", {"radius": 0.75}], ["do", "c", "shift", [[0.5, -0.5, 0.0]]]],
        ["new", "f", "Blink", "$c"], ["c"], add=["c"]),
    case("Blink a group twice and hide it at the end", 30, PAIR,
         ["new", "f", "Blink", "$g", {"time_on": 0.2, "time_off": 0.3, "blinks": 2, "hide_at_end": True}],
         ["g"], add=["g"]),
    # `introducer`: a Succession's `_setup_scene` adds what its members act on at its start.
    case("Blink of a shape not on screen, as an introducer", 45, [
        ["new", "c", "Circle", {"radius": 0.75, "fill_opacity": 0.5}], ["do", "c", "shift", [[0.5, -0.5, 0.0]]]],
        ["new", "f", "Blink", "$c", {"introducer": True}], ["c"]),
]

if __name__ == "__main__":
    generate("v5_indication", CASES, __file__)
