"""Golden: Manim CE 0.20.1's fading animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_fading.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

# A square with a fill at half opacity and a coloured stroke: the fade multiplies both.
SQUARE = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 0.5, "stroke_width": 6}],
          ["do", "sq", "set_fill", [{"color": "#58C4DD"}]], ["do", "sq", "set_stroke", [{"color": "#FC6255"}]],
          ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
PAIR = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]]]
DOT = [["new", "d", "Square", {"side_length": 0.2}], ["do", "d", "shift", [[-3.0, 2.0, 0.0]]]]


def fade(name, cls, frames=15, steps=SQUARE, subjects=("$sq",), watch=("sq",), add=None, **kw):
    """One fade of `subjects`; `add`: what is on the scene before it (by default a FadeOut's subjects)."""
    kw.setdefault("run_time", frames / 30)
    if add is None:
        add = list(watch) if cls == "FadeOut" else []
    return dict(name=name, frames=frames, play="f", watch=list(watch), add=add,
                steps=steps + [["new", "f", cls, *subjects, kw]])


CASES = [
    dict(name="FadeIn by its defaults", frames=30, play="f", watch=["sq"], steps=SQUARE + [["new", "f", "FadeIn", "$sq"]]),
    fade("FadeIn with a shift: from behind its place", "FadeIn", shift=[0.0, 1.0, 0.0]),
    fade("FadeIn with a scale: from 1.5 times its size about its centre", "FadeIn", scale=1.5),
    fade("FadeIn with a shift and a scale", "FadeIn", shift=[-1.0, 0.5, 0.0], scale=0.25),
    fade("FadeIn from a target position", "FadeIn", target_position=[-2.0, -1.0, 0.0]),
    # A mobject named as a place is read when the animation starts here, so it is on the scene.
    fade("FadeIn from a mobject's place, scaled", "FadeIn", steps=SQUARE + DOT, target_position="$d", scale=0.5,
         add=["d"]),
    fade("FadeIn of two mobjects: one collection, one about-point", "FadeIn", steps=PAIR, subjects=("$a", "$b"),
         watch=("a", "b"), shift=[0.0, -1.0, 0.0], scale=2.0),
    fade("FadeIn of a group under a lag", "FadeIn", frames=30, steps=PAIR + [["new", "g", "VGroup", "$a", "$b"]],
         subjects=("$g",), watch=("g",), lag_ratio=0.5),
    dict(name="FadeOut by its defaults", frames=30, play="f", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "f", "FadeOut", "$sq"]]),
    fade("FadeOut with a shift", "FadeOut", shift=[0.0, 1.0, 0.0]),
    fade("FadeOut with a scale", "FadeOut", scale=0.5),
    fade("FadeOut to a mobject's place, scaled", "FadeOut", steps=SQUARE + DOT, target_position="$d", scale=0.5,
         add=["sq", "d"]),
    fade("FadeOut of two mobjects, linear", "FadeOut", steps=PAIR + [["new", "lin", "rate_linear"]],
         subjects=("$a", "$b"), watch=("a", "b"), shift=[1.0, 0.0, 0.0], scale=0.5, rate_func="$lin"),
    # What the clean-up leaves (`interpolate(0)`), seen by adding the subject again after it.
    dict(fade("FadeOut with a shift and a scale, then added again: whole", "FadeOut", shift=[0.0, 1.0, 0.0], scale=0.5),
         add_after=["sq"]),
    dict(fade("FadeOut with a shift and a scale, its rate reversed, then added again: faded", "FadeOut",
              shift=[0.0, 1.0, 0.0], scale=0.5, reverse_rate_function=True), add_after=["sq"]),
    dict(fade("FadeOut of a group under a lag, linear, its rate reversed, then added again", "FadeOut", frames=30,
              steps=PAIR + [["new", "g", "VGroup", "$a", "$b"], ["new", "lin", "rate_linear"]], subjects=("$g",),
              watch=("g",), shift=[1.0, 0.0, 0.0], lag_ratio=0.5, rate_func="$lin", reverse_rate_function=True),
         add_after=["g"]),
]

if __name__ == "__main__":
    generate("v5_fading", CASES, __file__)
