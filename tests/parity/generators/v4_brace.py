"""Golden: Manim CE 0.20.1's braces (`manim/mobject/svg/brace.py`; C3 V4, done-means 1).
The sweep is registered here: each constructor parameter at its default and at values
that change the construction's branch (directions down, up, left, right, diagonal and
not of unit length; a target narrower than the template, so the straight runs are
clamped to zero, a target of zero width, and wider ones; `sharpness`, `buff` and
style; a shape, a turned shape and a group as the target), `BraceBetweenPoints` with
and without a direction and with its points in both orders, `ArcBrace` by default, at
radii of one and more, between 0.3 and 1 and under 0.3, with a negative angle and
inside the arc, and the reads `get_tip` and `get_direction`, and `put_at_tip` beside the
tip and centred on it, with and without `buff`. The targets are recorded too: a brace
leaves its target where it was. `get_tex` (a typeset label) is in `test_brace.py`.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_brace.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import do, get, new, run_cases  # noqa: E402

RED, GREEN = "#FC6255", "#83C167"
READS = (get("b", "get_tip"), get("b", "get_direction"))
UP, DOWN, LEFT, RIGHT = [0.0, 1.0, 0.0], [0.0, -1.0, 0.0], [-1.0, 0.0, 0.0], [1.0, 0.0, 0.0]


def on(target: list, *args, cls: str = "Brace", **kwargs) -> list:
    """Steps: the target `s` built by `target`, a brace `b` of it, and the reads."""
    return [*target, new("b", cls, "$s", *args, **kwargs), *READS]


SQUARE = [new("s", "Square")]
WIDE = [new("s", "Rectangle", width=5.0, height=1.0), do("s", "shift", [[0.4, -0.7, 0.0]])]
NARROW = [new("s", "Square", side_length=0.3), do("s", "shift", [[1.0, 0.5, 0.0]])]
TURNED = [new("s", "Triangle"), do("s", "rotate", [0.4]), do("s", "shift", [[-1.0, 0.3, 0.0]])]
GROUP = [new("c", "Circle", radius=0.6), new("q", "Square", side_length=0.8), do("q", "shift", [[2.0, 1.0, 0.0]]),
         new("s", "VGroup", "$c", "$q")]


def arc_brace(*arc_args, direction=None, **arc_kwargs) -> list:
    kw = {} if direction is None else {"direction": direction}
    return [new("a", "Arc", *arc_args, **arc_kwargs), new("b", "ArcBrace", "$a", **kw), *READS]


def tip_put(direction, put_kwargs: dict) -> list:
    return [new("s", "Rectangle", width=3.0, height=1.0), new("b", "Brace", "$s", direction),
            new("t", "Circle", radius=0.4), do("t", "shift", [[2.0, 3.0, 0.0]]),
            do("b", "put_at_tip", ["$t"], put_kwargs), get("t", "get_center")]


CASES = [
    ("Brace default", on(SQUARE)),
    ("Brace up", on(SQUARE, UP)),
    ("Brace left", on(WIDE, LEFT)),
    ("Brace right", on(WIDE, direction=RIGHT)),
    ("Brace diagonal", on(WIDE, [1.0, 1.0, 0.0])),
    ("Brace direction not of unit length", on(TURNED, [0.3, -2.0, 0.0])),
    ("Brace direction up-left, long", on(GROUP, [-3.0, 1.5, 0.0])),
    ("Brace narrow target, runs clamped to zero", on(NARROW)),
    ("Brace narrow target, up", on(NARROW, UP)),
    ("Brace target of zero width", on([new("s", "Line", [0.0, 1.0, 0.0], [0.0, -1.0, 0.0])])),
    ("Brace wide target", on(WIDE)),
    ("Brace sharpness 0.5", on(WIDE, sharpness=0.5)),
    ("Brace sharpness 1", on(SQUARE, sharpness=1)),
    ("Brace sharpness 3.7", on(NARROW, sharpness=3.7)),
    ("Brace buff 0", on(SQUARE, buff=0.0)),
    ("Brace buff 0.75, left", on(SQUARE, LEFT, buff=0.75)),
    ("Brace styled", on(SQUARE, color=RED, z_index=2)),
    ("Brace fill and stroke", on(WIDE, fill_color=GREEN, fill_opacity=0.5, stroke_color=RED, stroke_width=2)),
    ("Brace turned target", on(TURNED)),
    ("Brace group target", on(GROUP)),
    ("Brace group target, right", on(GROUP, RIGHT, sharpness=1.5, buff=0.1)),
    ("Brace of a circle off the origin", on([new("s", "Circle", radius=1.3), do("s", "shift", [[2.0, -1.0, 0.0]])],
                                            [0.6, 0.8, 0.0])),
    ("BraceBetweenPoints default direction", [new("b", "BraceBetweenPoints", [-1.0, 0.0, 0.0], [2.0, 1.0, 0.0]),
                                              *READS]),
    ("BraceBetweenPoints reversed", [new("b", "BraceBetweenPoints", [2.0, 1.0, 0.0], [-1.0, 0.0, 0.0]), *READS]),
    ("BraceBetweenPoints vertical", [new("b", "BraceBetweenPoints", [0.5, -2.0, 0.0], [0.5, 1.5, 0.0]), *READS]),
    ("BraceBetweenPoints direction up", [new("b", "BraceBetweenPoints", [-1.0, 0.0, 0.0], [2.0, 1.0, 0.0], UP),
                                         *READS]),
    ("BraceBetweenPoints direction, styled", [new("b", "BraceBetweenPoints", [0.0, 0.0, 0.0], [0.4, 0.1, 0.0],
                                                  direction=[-1.0, -1.0, 0.0], sharpness=4, color=GREEN), *READS]),
    ("ArcBrace default", [new("b", "ArcBrace"), *READS]),
    ("ArcBrace default, left", [new("b", "ArcBrace", direction=LEFT), *READS]),
    ("ArcBrace radius 1", arc_brace(radius=1.0, start_angle=0.5, angle=1.0)),
    ("ArcBrace radius 2.5, off the origin", arc_brace(radius=2.5, start_angle=0.3, angle=1.2,
                                                       arc_center=[1.0, -0.5, 0.0])),
    ("ArcBrace radius 0.6", arc_brace(radius=0.6, start_angle=-0.4, angle=2.2)),
    ("ArcBrace radius 0.3", arc_brace(radius=0.3, angle=1.5)),
    ("ArcBrace radius 0.2", arc_brace(radius=0.2, start_angle=1.0, angle=2.0)),
    ("ArcBrace negative angle", arc_brace(radius=1.5, start_angle=2.0, angle=-1.3)),
    ("ArcBrace inside", arc_brace(radius=2.0, start_angle=0.2, angle=2.5, direction=LEFT)),
    ("ArcBrace inside, small", arc_brace(radius=0.5, start_angle=0.2, angle=2.5, direction=LEFT)),
    ("put_at_tip beside", tip_put(DOWN, {})),
    ("put_at_tip beside, buff", tip_put(UP, {"buff": 0.5})),
    ("put_at_tip beside, diagonal", tip_put([1.0, -1.0, 0.0], {"buff": 0.1})),
    ("put_at_tip centred", tip_put(DOWN, {"use_next_to": False})),
    ("put_at_tip centred, buff", tip_put(LEFT, {"use_next_to": False, "buff": 0.6})),
    ("put_at_tip centred, diagonal", tip_put([-1.0, 2.0, 0.0], {"use_next_to": False})),
]


if __name__ == "__main__":
    print(run_cases("v4_brace", CASES, __file__))
