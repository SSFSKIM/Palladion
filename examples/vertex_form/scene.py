"""An original 2D scene of the pre-calculus kind (K9.c, G7): the parabola y = x^2 is drawn,
then shifted right, lowered and widened into y = 1/2 (x - 2)^2 - 1 while each step's
equation joins a column beside it, and a point with its tangent rides along the result,
for about nine seconds.

    python3 examples/vertex_form/scene.py --all --out <dir>

Every moving part reads trackers through expressions (C3's idiom for Manim's updaters): the
curve is a polyline whose corners are expressions of the shift h, the lift k, the stretch a
and the share of it drawn so far, so it is drawn progressively and then carried; the point
is driven along the current curve by its own parameter u, and the tangent segment and the
drop to the axis follow it.
"""

import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import (GREY_A, GREY_C, GREY_D, LEFT, ORANGE, TEAL_C, Dot, FadeIn, Line, MathTex, Parallel,  # noqa: E402
                       Scene, Sequential, Text, ValueTracker, VMobject, Wait)
from palladion.expr import sqrt  # noqa: E402
from palladion.mobject import point  # noqa: E402

S = 1.05                              # scene units per unit of the graph
O = np.array([-3.0, -1.0, 0.0])       # where the graph's origin sits on screen
X_RANGE, Y_RANGE = (-3, 5), (-2, 4)   # the axes, in the graph's units
HALF = 2.0                            # the curve spans vertex +- HALF
CORNERS = 120                         # corners of the curve
TANGENT = 0.95                        # half the tangent segment's length, on screen

scene = Scene(fps=60)
drawn = ValueTracker(0.0, key="drawn")   # share of the curve drawn
h = ValueTracker(0.0, key="h")           # shift right
k = ValueTracker(0.0, key="k")           # lift
a = ValueTracker(1.0, key="a")           # stretch
u = ValueTracker(0.0, key="u")           # the rider's offset from the vertex
H, K, A, U, P = h.value, k.value, a.value, u.value, drawn.value


def screen(x, y):
    return [O[0] + S * x, O[1] + S * y, 0.0]


def placed(mob, at):
    """A text placed by its node's translation (its box is read at the hand-over, so it centres
    there): `move_to` would read the ink box while the module builds."""
    mob.node.translation = tuple(float(v) for v in at)
    return mob


# The fixed picture: two axes with unit ticks, two tick labels, a title.
x_axis = Line(screen(X_RANGE[0], 0), screen(X_RANGE[1], 0), color=GREY_C, stroke_width=2, key="x_axis")
y_axis = Line(screen(0, Y_RANGE[0]), screen(0, Y_RANGE[1]), color=GREY_C, stroke_width=2, key="y_axis")
ticks = ([Line(screen(x, -0.08), screen(x, 0.08), color=GREY_C, stroke_width=2, key=f"xtick{x}")
          for x in range(X_RANGE[0], X_RANGE[1] + 1) if x]
         + [Line(screen(-0.08, y), screen(0.08, y), color=GREY_C, stroke_width=2, key=f"ytick{y}")
            for y in range(Y_RANGE[0], Y_RANGE[1] + 1) if y])
two = placed(MathTex("2", font_size=30, color=GREY_C, key="two"), screen(2, -0.45))
minus_one = placed(MathTex("-1", font_size=30, color=GREY_C, key="minus_one"), screen(-0.5, -1))
title = placed(Text("Shift, lift, stretch", font_size=36, key="title"), (4.3, 3.2, 0.0))

# The equation column, one line per step.
steps = [r"y = x^2", r"y = (x - 2)^2", r"y = (x - 2)^2 - 1", r"y = \tfrac{1}{2}(x - 2)^2 - 1"]
equations = [placed(MathTex(tex, font_size=34, color=TEAL_C if i == len(steps) - 1 else GREY_A, key=f"step{i}"),
                    (3.4, 2.0 - 0.95 * i, 0.0)) for i, tex in enumerate(steps)]
title.align_to(equations[0], LEFT)
for line in equations[1:]:  # every line begins "y =": left edges aligned put the equals signs in a column
    line.align_to(equations[0], LEFT)
vertex_label = placed(MathTex("(2, -1)", font_size=28, color=ORANGE, key="vertex_label"), screen(2, -1.65))

# The moving picture: the curve, its parent's ghost, the vertex and the rider with its tangent.
curve = VMobject(expression_points=True, color=TEAL_C, stroke_width=5, key="curve").set_points_as_corners(
    [point(screen(H + s, A * s * s + K)) for s in (-HALF + 2 * HALF * P * i / CORNERS for i in range(CORNERS + 1))])
ghost = VMobject(color=GREY_D, stroke_width=3, key="ghost").set_points_as_corners(
    [screen(s, s * s) for s in np.linspace(-HALF, HALF, CORNERS + 1)])
vertex = Dot(radius=0.07, color=ORANGE, key="vertex").move_to(point(screen(H, K)))
rider_at = point(screen(H + U, A * U * U + K))
slope = 2 * A * U
norm = sqrt(1 + slope * slope)
along = point([TANGENT / norm, TANGENT * slope / norm, 0.0])
tangent = Line(rider_at - along, rider_at + along, color=ORANGE, stroke_width=4, key="tangent")
drop = Line(point(screen(H + U, 0)), rider_at, color=GREY_C, stroke_width=1.5, stroke_opacity=0.7, key="drop")
rider = Dot(radius=0.1, color=ORANGE, key="rider").move_to(rider_at)

scene.add(drawn, h, k, a, u, x_axis, y_axis, *ticks, curve)
scene.timeline = Sequential(
    FadeIn(title, two, minus_one, equations[0], run_time=0.8, key="intro"),
    drawn.animate(run_time=1.4, key="draw").set_value(1.0),
    Parallel(h.animate(run_time=1.3, key="shift").set_value(2.0),
             FadeIn(ghost, equations[1], vertex, run_time=0.6, key="shift_in")),
    Parallel(k.animate(run_time=1.0, key="lift").set_value(-1.0), FadeIn(equations[2], run_time=0.6, key="lift_in")),
    Parallel(a.animate(run_time=1.0, key="stretch").set_value(0.5),
             FadeIn(equations[3], vertex_label, drop, tangent, rider, run_time=0.6, key="stretch_in")),
    u.animate(run_time=1.0, key="ride_out").set_value(1.9),
    u.animate(run_time=1.6, key="ride_back").set_value(-1.9),
    Wait(0.6, key="rest"),
)

if __name__ == "__main__":
    palladion.run(scene)
