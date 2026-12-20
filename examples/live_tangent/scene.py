"""A changing parabola and its tangent. Run with --sheet or --encode.

The line and slope read the same analytic attachment. Neither needs to
know the derivative, the duration or the easing of the sweep.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import (Axes, Create, DecimalNumber, Dot, FadeIn, Line, MathTex, Parallel, Scene,  # noqa: E402
                       Sequential, Text, ValueTracker, Wait)
from palladion.mobject import point  # noqa: E402
from palladion.timeline import view  # noqa: E402

CURVE, TANGENT, INK = "#399dc8", "#db8635", "#f7f5ef"


def build(*, duration=4., coefficient=.75, follow=.09, capture_at=None):
    s = Scene(fps=30)
    # Equal units: the slope of the line on screen is the mathematical slope.
    axes = Axes(x_range=(-3, 3), y_range=(0, 4), x_length=7.2, y_length=4.8, tips=False,
                axis_config={"color": "#667585", "stroke_width": 2}, key="axes").shift((-2.6, .6, 0.))
    a = ValueTracker(.4, key="coefficient")
    saved = ValueTracker(a.value, key="held_coefficient")

    def parabola(control, **style):
        return axes.plot(lambda x: control.value * x**2, x_range=(-2., 2.), **style)

    comparison = parabola(saved, color="#485462", stroke_width=3, key="held")
    curve = parabola(a, color=CURVE, stroke_width=6, key="parabola")
    tip = curve.reveal_tip
    p, v = tip.point, tip.tangent
    arm = Line(p - 1.2*v, p + 1.2*v, color=TANGENT, stroke_width=5, key="tangent")
    marker = Dot(radius=.095, color=INK, key="contact").move_to(p)
    tag = MathTex("P", font_size=34, color=INK, key="point_label")
    label_position = p + .42 * point([-v[1], v[0], 0.])
    tag.node.translation = tuple(label_position)
    backing = Dot(radius=.22, color="#000000", key="mask").move_to(label_position)

    def place(item, x, y):
        item.node.translation = (x, y, 0.)
        return item

    guide = Line((p[0], axes.c2p(0, 0)[1], 0.), p, color="#8292a2", stroke_width=2, key="abscissa")
    for name, x, y in (("x", 3.2, 0.), ("y", 0., 4.25)):
        s.add(place(MathTex(name, font_size=31, color=INK, key=name), *axes.c2p(x, y)[:2]))

    title = place(Text("Slope at a point", font_size=39, color=INK, key="title"), 4., 2.2)
    formula = place(MathTex(r"y = a x^2", font_size=48, color=INK, key="formula"), 4., 1.05)
    slope = place(MathTex(r"m = 2ax", font_size=48, color=INK, key="slope"), 4., -.65)
    s.add(axes, a, saved, comparison, guide, curve, arm, marker, backing, tag, title, formula, slope)
    for key, y, color, value in (("a", .35, CURVE, a.value), ("m", -1.35, TANGENT, v[1] / v[0])):
        s.add(Line((2.65, y, 0.), (3.1, y, 0.), color=color, stroke_width=5, key=key + "_swatch"),
              place(MathTex(key + " =", font_size=35, color=INK, key=key + "_label"), 3.62, y),
              place(DecimalNumber(value, value_range=(-5, 5), font_size=35, color=INK,
                                  include_sign=True, key=key + "_value"), 4.8, y))

    x_value = DecimalNumber(axes.p2c(p)[0], value_range=(-3, 3), include_sign=True,
                            font_size=32, color=INK, key="abscissa_value")
    s.add(place(x_value, p[0], axes.c2p(0, 0)[1] - .43))
    view.set_frame(s, center=(follow * (p[0] + 2.6), 0.), height=8.)
    s.timeline = Sequential(
        Parallel(Create(curve, run_time=duration), FadeIn(guide, run_time=.7),
                 a.animate(run_time=duration).set_value(coefficient),
                 # Freeze the comparison at its own cue, even mid-sweep.
                 Sequential(Wait(duration if capture_at is None else capture_at),
                            saved.animate(run_time=0).set_value(a.value))),
        Wait(.6), a.animate(run_time=1.6).set_value(.4), Wait(.7))
    return s


if __name__ == "__main__":
    palladion.run(build())
