"""Golden: Manim CE 0.20.1's creation animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_creation.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

SQUARE = [["new", "sq", "Square", {"side_length": 1.5}], ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
THREE = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
         ["new", "c", "Triangle"],
         ["new", "g", "VGroup", "$a", "$b", "$c"]]
# Paint the stroke-then-fill reveals change: a fill at 0.8 under a stroke, a fill with no
# stroke (its outline takes its stroke colour all the same), a wide coloured stroke and no fill.
FILLED = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 0.8}],
          ["do", "a", "set_fill", [{"color": "#58C4DD"}]], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
          ["new", "b", "Triangle", {"fill_opacity": 1.0, "stroke_width": 0}],
          ["do", "b", "set_fill", [{"color": "#FC6255"}]], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
          ["new", "c", "Square", {"side_length": 0.5, "stroke_width": 6}],
          ["do", "c", "set_stroke", [{"color": "#83C167"}]],
          ["new", "g", "VGroup", "$a", "$b", "$c"]]
# The same paint on three triangles, for the reveals by count (fewer points to record).
TRIANGLES = [["new", "a", "Triangle", {"fill_opacity": 0.8}], ["do", "a", "set_fill", [{"color": "#58C4DD"}]],
             ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
             ["new", "b", "Triangle", {"fill_opacity": 1.0, "stroke_width": 0}],
             ["do", "b", "set_fill", [{"color": "#FC6255"}]], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
             ["new", "c", "Triangle", {"stroke_width": 6}], ["do", "c", "scale", [0.5]],
             ["do", "c", "set_stroke", [{"color": "#83C167"}]],
             ["new", "g", "VGroup", "$a", "$b", "$c"]]
FILLED_SQUARE = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 1.0}],
                 ["do", "sq", "set_fill", [{"color": "#FFFF00"}]], ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
LIN = [["new", "lin", "rate_linear"]]
# A red-stroked square holding a blue-stroked circle: Manim's outline sets each member's
# stroke over its family, the outermost first, so both are outlined in red.
NESTED = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 0.6}],
          ["do", "sq", "set_fill", [{"color": "#FFFF00"}]], ["do", "sq", "set_stroke", [{"color": "#FC6255"}]],
          ["new", "ci", "Circle", {"radius": 0.4, "fill_opacity": 0.8}],
          ["do", "ci", "set_fill", [{"color": "#83C167"}]], ["do", "ci", "set_stroke", [{"color": "#58C4DD"}]],
          ["do", "sq", "add", ["$ci"]],
          ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]


def lines(n: int, name: str = "g") -> list:
    """`n` short strokes in a row, a group: Write's member count, cheaply."""
    steps = [["new", f"l{i}", "Line", [-3.0 + 0.3 * i, -0.2, 0.0], [-2.9 + 0.3 * i, 0.2, 0.0]] for i in range(n)]
    return steps + [["new", name, "VGroup", *(f"$l{i}" for i in range(n))]]


def long_group() -> list:
    """21 members: 18 strokes and 3 small filled triangles (Write's default lag 4/21)."""
    steps = lines(18, "strokes")
    for i in range(3):
        steps += [["new", f"t{i}", "Triangle", {"fill_opacity": 0.5}], ["do", f"t{i}", "scale", [0.2]],
                  ["do", f"t{i}", "shift", [[-1.0 + 0.6 * i, 1.0, 0.0]]]]
    return steps + [["new", "g", "VGroup", "$strokes", "$t0", "$t1", "$t2"]]


def case(name, frames, steps, cls, *args, watch=("g",), add=(), **kw):
    return dict(name=name, frames=frames, play="x", watch=list(watch), add=list(add),
                steps=steps + [["new", "x", cls, *args, kw]])


CASES = [
    dict(name="Create a square", frames=30, play="c", watch=["sq"], steps=SQUARE + [["new", "c", "Create", "$sq"]]),
    dict(name="Create a group: one member after another (lag ratio 1)", frames=60, play="c", watch=["g"],
         steps=THREE + [["new", "c", "Create", "$g", {"run_time": 2}]]),
    dict(name="Create a group with a lag of a quarter, linear", frames=45, play="c", watch=["g"], steps=THREE + [
        ["new", "lin", "rate_linear"],
        ["new", "c", "Create", "$g", {"run_time": 1.5, "lag_ratio": 0.25, "rate_func": "$lin"}]]),
    # Uncreate: Create with the rate function reversed (each member's sub-alpha is
    # rate(1 - (value - lower))), removed at its end.
    case("Uncreate a square", 30, SQUARE, "Uncreate", "$sq", watch=("sq",), add=("sq",)),
    case("Uncreate a group: the first member goes first", 30, FILLED, "Uncreate", "$g", add=("g",)),
    case("Uncreate a group with a lag of a quarter, linear", 15, FILLED + LIN, "Uncreate", "$g", add=("g",),
         run_time=0.5, lag_ratio=0.25, rate_func="$lin"),
    # DrawBorderThenFill: the outline drawn in the first half of each member's progress,
    # then its style interpolated to the member's own.
    case("DrawBorderThenFill by its defaults (2 s, double_smooth)", 60, FILLED_SQUARE, "DrawBorderThenFill", "$sq",
         watch=("sq",)),
    case("DrawBorderThenFill of a group: a stroke colour and width, a lag of a half", 15, FILLED, "DrawBorderThenFill",
         "$g", run_time=0.5, stroke_width=5, stroke_color={"color": "#FFFF00"}, lag_ratio=0.5),
    case("DrawBorderThenFill reversed, linear, not an introducer", 15, FILLED + LIN, "DrawBorderThenFill", "$g",
         add=("g",), run_time=0.5, rate_func="$lin", reverse_rate_function=True, introducer=False),
    # Write: run time and lag from the number of drawn members.
    case("Write a short group (3 members: 1 s, lag 0.2)", 30, FILLED, "Write", "$g"),
    case("DrawBorderThenFill of a square holding a circle: both outlined in the square's stroke colour", 30,
         NESTED + LIN, "DrawBorderThenFill", "$sq", watch=("sq",), run_time=1, rate_func="$lin"),
    case("Write a square holding a circle: both outlined in the square's stroke colour", 30, NESTED, "Write", "$sq",
         watch=("sq",)),
    # Long groups: every member is drawn, a few are recorded (the first, the middle, the last).
    case("Write at its threshold (15 members: 2 s, lag 0.2)", 60, lines(15), "Write", "$g", watch=("l0", "l14")),
    case("Write a long group (21 members: 2 s, lag 4/21)", 60, long_group(), "Write", "$g",
         watch=("l0", "t2")),
    case("Write reversed and kept: the last member first", 15, FILLED, "Write", "$g", add=("g",), reverse=True,
         remover=False, run_time=0.5),
    case("Write with a stroke colour, a given run time and lag", 15, FILLED, "Write", "$g", run_time=0.5,
         lag_ratio=0.5, stroke_color={"color": "#FFFF00"}),
    case("Unwrite a group by its defaults: removed, the last member first", 30, FILLED, "Unwrite", "$g", add=("g",)),
    case("Unwrite not reversed: the first member first, kept on screen", 15, FILLED, "Unwrite", "$g", add=("g",),
         reverse=False, run_time=0.5),
    # SpiralIn: each shape flies in on a spiral about the group's centre and fades in.
    case("SpiralIn of three shapes by its defaults", 30, FILLED, "SpiralIn", "$g"),
    case("SpiralIn with a scale factor of 3 and a fade over half, linear", 15, FILLED + LIN, "SpiralIn", "$g",
         run_time=0.5, scale_factor=3, fade_in_fraction=0.5, rate_func="$lin"),
    case("SpiralIn of a nested group: the inner group is one shape", 15,
         FILLED + [["new", "inner", "VGroup", "$a", "$b"], ["new", "h", "VGroup", "$inner", "$c"]], "SpiralIn", "$h",
         watch=("h",), run_time=0.5),
    # Shown by count: each submobject's opacity set to 1 or 0 by the index the progress gives.
    case("ShowIncreasingSubsets by its defaults (floor, smooth, 1 s)", 30, TRIANGLES, "ShowIncreasingSubsets", "$g",
         add=("g",)),
    case("ShowIncreasingSubsets with ceil for its int_func", 15, TRIANGLES + [["new", "ceil", "numpy_ceil"]],
         "ShowIncreasingSubsets", "$g", add=("g",), int_func="$ceil", run_time=0.5),
    case("ShowIncreasingSubsets, linear: the counts land on whole numbers", 15, TRIANGLES + LIN,
         "ShowIncreasingSubsets", "$g", add=("g",), rate_func="$lin", run_time=0.5),
    case("ShowIncreasingSubsets with the rate function reversed", 15, TRIANGLES, "ShowIncreasingSubsets", "$g",
         add=("g",), reverse_rate_function=True, run_time=0.5),
    case("ShowSubmobjectsOneByOne by its defaults (ceil, smooth, 1 s)", 30, TRIANGLES, "ShowSubmobjectsOneByOne",
         "$g", add=("g",)),
    case("ShowSubmobjectsOneByOne, linear", 15, TRIANGLES + LIN, "ShowSubmobjectsOneByOne", "$g", add=("g",),
         rate_func="$lin", run_time=0.5),
]

if __name__ == "__main__":
    generate("v5_creation", CASES, __file__)
