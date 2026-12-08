"""Golden: Manim CE 0.20.1's arrow tips standing alone (`manim/mobject/geometry/tips.py`;
C3 V4, done-means 1): each shape at its defaults and with each parameter changed, and
the reads a tip defines. Tips on paths are in `v4_arc.py` and `v4_line.py`.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_tips.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import built, new, run_cases  # noqa: E402

READS = ("base", "tip_point", "vector", "tip_angle", "length")
TIPS = ["ArrowTriangleTip", "ArrowTriangleFilledTip", "ArrowCircleTip", "ArrowCircleFilledTip", "ArrowSquareTip",
        "ArrowSquareFilledTip", "StealthTip"]

CASES = [("ArrowTip is abstract", [new("m", "ArrowTip")])]
for tip in TIPS:
    CASES += [
        (f"{tip} default", built(tip, reads=READS)),
        (f"{tip} length, start angle, style", built(tip, length=0.6, start_angle=0.5, fill_opacity=0.4,
                                                     stroke_width=1, color="#FC6255", reads=READS)),
    ]
CASES += [
    ("ArrowTriangleTip width", built("ArrowTriangleTip", width=0.1, length=0.5, reads=READS)),
    ("ArrowTriangleFilledTip width", built("ArrowTriangleFilledTip", width=0.6, reads=READS)),
]


if __name__ == "__main__":
    print(run_cases("v4_tips", CASES, __file__))
