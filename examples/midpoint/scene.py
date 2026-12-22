"""A half-turn explains why midpoint rectangles integrate a straight line exactly.

Try count=5, slope=.75. Each triangle still fills the gap in its own strip.
"""

import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

INK, GOLD, BLUE = "#f7f5ef", "#ffbc65", "#58c7e4"


def build(*, count=4, slope=1.):
    s = P.Scene(fps=30)
    axes = P.Axes(x_range=(0, 4), y_range=(0, 5), x_length=10, y_length=5, tips=False,
                  axis_config={"color": "#849bac", "stroke_width": 2, "include_ticks": False})
    axes.shift(.5 * P.DOWN)
    m = P.ValueTracker(.25, key="slope")
    angle = P.ValueTracker(0., key="angle")

    def height(x):
        return 1 + m.value * x

    line = axes.plot(height, x_range=(0, 4), color=INK, stroke_width=4, key="line")
    dx = 4 / count
    strips = axes.get_riemann_rectangles(line, x_range=(0, 4), dx=dx, input_sample_type="center",
                                         width_scale_factor=1, color=BLUE, stroke_width=0,
                                         fill_opacity=.65, show_signed_area=False)
    s.add(m, angle, strips)
    pieces, dots = [], []
    cos, sin = X.cos(angle.value), X.sin(angle.value)
    for i, strip in enumerate(strips):
        strip.node.key = f"strip{i}"
        left, mid = i*dx, (i+.5)*dx
        pivot = axes.c2p(mid, height(mid))
        corner = axes.c2p(left, height(mid))
        tip = axes.c2p(left, height(left))
        if i:
            s.add(P.Line(axes.c2p(left, 0), tip, color="#102b36", stroke_width=2, key=f"edge{i}"))

        def turn(p):
            # Rotate in the picture: an x unit and a y unit are not the same length.
            u, v = p[0] - pivot[0], p[1] - pivot[1]
            return pivot[0] + u*cos - v*sin, pivot[1] + u*sin + v*cos, 0.

        s.add(P.Polygon(pivot, corner, tip, color="#000000", fill_opacity=1, stroke_width=0,
                        key=f"cut{i}"))
        pieces.append(P.Polygon(pivot, turn(corner), turn(tip), color=GOLD, fill_opacity=1,
                                stroke_width=0, key=f"piece{i}"))
        dots.append(P.Dot(radius=.075, color=INK).move_to(pivot))

    s.add(*pieces, axes, line, *dots,
          P.Text("The midpoint rule is exact for a line", font_size=40, color=INK).move_to(3.37 * P.UP),
          P.Text("A half-turn fills each gap", font_size=31, color=INK).move_to(3.51 * P.DOWN))
    s.timeline = P.Sequential(
        P.Wait(.5), m.animate(key="tilt", run_time=1.7, rate_func=P.smoothstep).set_value(slope),
        P.Wait(.55), angle.animate(key="turn", run_time=1.6, rate_func=P.smoothstep).set_value(-math.pi),
        P.Wait(1.))
    return s


if __name__ == "__main__":
    P.run(build())
