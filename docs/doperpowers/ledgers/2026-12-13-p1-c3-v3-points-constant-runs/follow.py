"""What an updater reads of a shape an animation moves, in Manim CE 0.20.1 (the pinned release).

Each scene plays one animation (run time 1, `linear`) and, at its progress `k / 10` for
k = 0..10, reads the moving shape's points as an updater of another object would at that
frame (the animation interpolated, then the read). The SDK's test builds the same scene
with each read written as a `.live` read that a dot follows, evaluates the package at
frames 0..10 (10 frames a second) and compares the dot's centre
(`python/palladion/mobject/tests/test_constant_points.py`). Written to `follow.json`;
floats are `float.hex`.

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 \\
        ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s follow.py
"""

import json
from pathlib import Path

import numpy as np
from manim import DOWN, LEFT, RIGHT, UP, Circle, Line, NumberLine, Rotate, linear


def rotate_line():
    line = Line(LEFT * 1.5 + DOWN * 0.5, RIGHT * 2 + UP)
    return line, Rotate(line, 1.2, rate_func=linear, run_time=1), {
        "get_end": lambda: line.get_end(),
        "get_start": lambda: line.get_start(),
        "point_from_proportion(0.3)": lambda: line.point_from_proportion(0.3),
        "points[1]": lambda: line.points[1],
    }


def scale_circle():
    c = Circle(radius=0.9).move_to([0.5, 0.2, 0])
    return c, c.animate(rate_func=linear, run_time=1).scale(1.6).build(), {
        "point_from_proportion(0.3)": lambda: c.point_from_proportion(0.3),
        "get_anchors()[2]": lambda: c.get_anchors()[2],
    }


def shift_number_line():
    n = NumberLine(x_range=[-3, 3, 1], length=5)
    return n, n.animate(rate_func=linear, run_time=1).shift(UP + RIGHT * 0.5).build(), {
        "n2p(1.5)": lambda: n.n2p(1.5),
        "get_end": lambda: n.get_end(),
    }


SCENES = {"rotate a line": rotate_line, "scale a circle": scale_circle, "shift a number line": shift_number_line}


def main() -> None:
    out = {}
    for name, make in SCENES.items():
        _, anim, reads = make()
        anim.begin()
        rows = {r: [] for r in reads}
        for k in range(11):
            anim.interpolate(k / 10)
            for r, f in reads.items():
                rows[r].append([float(x).hex() for x in np.asarray(f(), dtype=float)])
        out[name] = rows
    Path(__file__).with_name("follow.json").write_text(json.dumps(out, indent=1) + "\n")


if __name__ == "__main__":
    main()
