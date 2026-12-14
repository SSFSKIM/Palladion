"""A proportion of a path of two subpaths that an animation moves, in Manim CE 0.20.1 (the
pinned release): the case the SDK refuses rather than serve (a choice of curve at a gap that
a rounding difference flips).

The path runs from 2*LEFT to LEFT, then (a new subpath) from RIGHT to 2*RIGHT, and
`.animate.shift(RIGHT)` plays under `linear`. At progress k/10 the read is
`point_from_proportion(0.5)`, the boundary between the subpaths. Written to
`multi_subpath.json`; floats are `float.hex`. The SDK's test asserts that the read is refused
(`test_constant_points_scene.py`).

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 \\
        ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s multi_subpath.py
"""

import json
from pathlib import Path

import numpy as np
from manim import LEFT, RIGHT, VMobject, linear


def main() -> None:
    p = VMobject()
    p.set_points_as_corners([2 * LEFT, LEFT])
    p.start_new_path(RIGHT)
    p.add_line_to(2 * RIGHT)
    anim = p.animate(rate_func=linear, run_time=1).shift(RIGHT).build()
    anim.begin()
    rows = []
    for k in range(11):
        anim.interpolate(k / 10)
        rows.append([float(x).hex() for x in np.asarray(p.point_from_proportion(0.5), dtype=float)])
    Path(__file__).with_name("multi_subpath.json").write_text(json.dumps({"point_from_proportion(0.5)": rows},
                                                                         indent=1) + "\n")


if __name__ == "__main__":
    main()
