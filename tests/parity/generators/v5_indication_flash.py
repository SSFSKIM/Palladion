"""Golden: Manim CE 0.20.1's passing flashes and frames, frame by frame: `Flash`,
`ShowPassingFlash`, `ShowPassingFlashWithThinningStrokeWidth`, `Circumscribe` (C3 V5;
the runner and the golden's fields are `_v5.py`'s; the rest of `indication.py` is
`v5_indication.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_indication_flash.py

The mobjects an animation makes itself are watched through it: `Flash`'s lines
(`f.lines`), the copies of `ShowPassingFlashWithThinningStrokeWidth` and the frame of
`Circumscribe` (`f.animations.<i>.mobject`).
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import BLUE, DOT, PAIR, RED, SQUARE, case, rate  # noqa: E402

CIRCLE = [["new", "circle", "class_Circle"]]
FRAME = ["f.animations.0.mobject"]

CASES = [
    # Flash: its own lines, each a passing flash.
    case("Flash at a point, by its defaults", 30, [], ["new", "f", "Flash", [0.5, 1.0, 0.0]], ["f.lines"]),
    case("Flash at a mobject's centre, with its parameters, the members' rate function", 45, DOT + rate("rush_from"),
         ["new", "f", "Flash", "$d", {"line_length": 0.5, "num_lines": 5, "flash_radius": 0.3, "line_stroke_width": 6,
                                    "color": RED, "time_width": 0.3, "run_time": 1.5, "rate_func": "$rush_from"}],
         ["f.lines"], add=["d"]),
    # ShowPassingFlash: a sliver of the path, both ends moving; it introduces and removes.
    case("ShowPassingFlash by its defaults", 30, SQUARE, ["new", "f", "ShowPassingFlash", "$sq"], ["sq"]),
    case("ShowPassingFlash of a mobject on the scene, a wide sliver", 30, SQUARE,
         ["new", "f", "ShowPassingFlash", "$sq", {"time_width": 0.5}], ["sq"], add=["sq"]),
    case("ShowPassingFlash of a group under a lag, linear", 45, PAIR + rate("linear"),
         ["new", "f", "ShowPassingFlash", "$g", {"time_width": 0.3, "lag_ratio": 0.5, "rate_func": "$linear",
                                                 "run_time": 1.5}], ["g"]),
    case("ShowPassingFlashWithThinningStrokeWidth: copies, each thinner and shorter", 30, SQUARE,
         ["new", "f", "ShowPassingFlashWithThinningStrokeWidth", "$sq", {"n_segments": 4, "time_width": 0.4}],
         [f"f.animations.{i}.mobject" for i in range(4)]),
    case("ShowPassingFlashWithThinningStrokeWidth by its defaults (three of its ten copies recorded)", 30, SQUARE,
         ["new", "f", "ShowPassingFlashWithThinningStrokeWidth", "$sq"],
         [f"f.animations.{i}.mobject" for i in (0, 5, 9)]),
    # Circumscribe: a frame of its own, around the subject when it starts.
    case("Circumscribe by its defaults: a rectangle's passing flash", 30, SQUARE,
         ["new", "f", "Circumscribe", "$sq"], FRAME, add=["sq"]),
    case("Circumscribe a group with a circle, drawn then faded out", 45, PAIR + CIRCLE,
         ["new", "f", "Circumscribe", "$g", {"shape": "$circle", "fade_out": True, "run_time": 1.5, "color": BLUE,
                                             "buff": 0.25}], FRAME, add=["g"]),
    case("Circumscribe with a buffer of its own along each axis", 30, SQUARE,
         ["new", "f", "Circumscribe", "$sq", {"buff": [0.4, 0.1], "fade_in": True, "fade_out": True}], FRAME,
         add=["sq"]),
    case("Circumscribe faded in and out, a wide buffer, thin", 30, SQUARE,
         ["new", "f", "Circumscribe", "$sq", {"fade_in": True, "fade_out": True, "buff": 0.4, "stroke_width": 2}],
         FRAME, add=["sq"]),
    case("Circumscribe faded in, then undrawn (a reversed frame)", 30, SQUARE,
         ["new", "f", "Circumscribe", "$sq", {"fade_in": True}], FRAME, add=["sq"]),
    case("Circumscribe with a circle, a wide sliver, a rate function of the group", 30, SQUARE + CIRCLE
         + rate("rush_into"), ["new", "f", "Circumscribe", "$sq", {"shape": "$circle", "time_width": 2,
                                                                   "rate_func": "$rush_into"}], FRAME, add=["sq"]),
]

if __name__ == "__main__":
    generate("v5_indication_flash", CASES, __file__)
