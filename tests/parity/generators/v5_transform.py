"""Golden: Manim CE 0.20.1's tween-shaped transforms, frame by frame (C3 V5; the runner
and the golden's fields are `_v5.py`'s): `FadeToColor`, `ScaleInPlace`,
`ShrinkToCenter`, `CyclicReplace`, `Swap`. The morph family of the module is M3's.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

SQUARE = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 0.5, "stroke_width": 6}],
          ["do", "sq", "set_fill", [{"color": "#58C4DD"}]], ["do", "sq", "set_stroke", [{"color": "#FC6255"}]],
          ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
# Three objects of different sizes and colours; `g` holds the first two.
THREE = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
         ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
         ["new", "c", "Circle", {"radius": 0.4, "color": "#83C167"}], ["do", "c", "shift", [[0.5, 2.0, 0.0]]],
         ["new", "g", "VGroup", "$a", "$b"]]
LINEAR = [["new", "lin", "rate_linear"]]
YELLOW = {"color": "#FFFF00"}


def case(name, cls, *args, frames=15, steps=SQUARE, watch=("sq",), add=None, **kw):
    """One animation of `args` (`"$name"` for an object); by default what is watched is on
    the scene before it."""
    kw.setdefault("run_time", frames / 30)
    return dict(name=name, frames=frames, play="anim", watch=list(watch),
                add=list(watch) if add is None else add,
                steps=steps + [["new", "anim", cls, *args, kw]])


CASES = [
    dict(name="FadeToColor of a square", frames=30, play="anim", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "anim", "FadeToColor", "$sq", YELLOW]]),
    case("FadeToColor of a group under a lag, linear", "FadeToColor", "$g", {"color": "#9A72AC"}, frames=30,
         steps=THREE + LINEAR, watch=("g",), lag_ratio=0.5, rate_func="$lin"),
    dict(name="ScaleInPlace of a square", frames=30, play="anim", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "anim", "ScaleInPlace", "$sq", 2.0]]),
    case("ScaleInPlace of a group by a negative factor: one centre", "ScaleInPlace", "$g", -0.5, steps=THREE,
         watch=("g",)),
    dict(name="ShrinkToCenter of a square", frames=30, play="anim", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "anim", "ShrinkToCenter", "$sq"]]),
    case("ShrinkToCenter of a group, there and back", "ShrinkToCenter", "$g", steps=THREE + [
        ["new", "tab", "rate_there_and_back"]], watch=("g",), rate_func="$tab"),
    dict(name="CyclicReplace of three by its defaults: a quarter arc", frames=30, play="anim", watch=["a", "b", "c"],
         add=["a", "b", "c"], steps=THREE + [["new", "anim", "CyclicReplace", "$a", "$b", "$c"]]),
    case("CyclicReplace along a half turn", "CyclicReplace", "$a", "$b", "$c", steps=THREE, watch=("a", "b", "c"),
         path_arc=3.141592653589793),
    case("CyclicReplace along a straight path (under Manim's threshold)", "CyclicReplace", "$a", "$b", "$c",
         steps=THREE, watch=("a", "b", "c"), path_arc=0.005),
    case("CyclicReplace of a group and a circle, clockwise, linear", "CyclicReplace", "$g", "$c",
         steps=THREE + LINEAR, watch=("g", "c"), path_arc=-2.0, rate_func="$lin"),
    # Manim's Group ignores a repeated mobject: the cycle is of a and b only.
    case("CyclicReplace with a repeated argument: one cycle of the distinct members", "CyclicReplace", "$a", "$a",
         "$b", steps=THREE, watch=("a", "b")),
    dict(name="Swap of two by its defaults", frames=30, play="anim", watch=["a", "c"], add=["a", "c"],
         steps=THREE + [["new", "anim", "Swap", "$a", "$c"]]),
    case("Swap under a lag", "Swap", "$g", "$c", frames=30, steps=THREE, watch=("g", "c"), lag_ratio=0.5),
]

if __name__ == "__main__":
    generate("v5_transform", CASES, __file__)
