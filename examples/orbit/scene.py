"""A full turn of a rotating field with a periodically changing radial component.

Change gain or seconds. Both the field and the particle read the same
angle; the solution curve is analytic, not a history of Euler steps.
"""

import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

INK, GOLD, MUTE = "#f7f5ef", "#ffbc65", "#bfc6cf"


def build(*, gain=.4, seconds=8):
    if not -.5 <= gain <= .5:
        raise ValueError("Choose a gain between −0.5 and 0.5 to keep the orbit inside this view")
    s = P.Scene(fps=30)
    clock = P.ValueTracker(0., key="angle")
    t = clock.value
    a = gain * X.cos(t)

    def velocity(p):
        x, y, _ = p
        return (a*x - y, x + a*y)

    def orbit(u):
        r = 1.7 * X.exp(gain * X.sin(u))
        return (r * X.cos(u), r * X.sin(u), 0.)

    center = (-3., 0., 0.)
    grid = (-3., 3., .75)
    field = P.VectorField(velocity, x_range=grid, y_range=grid, colors=("#275976", "#64c1db"),
                          magnitude_range=(0., 4.), key="wind")
    arrow = field.get_vector(orbit(t), key="velocity").set_color(GOLD).scale(2.15, about_point=orbit(t))
    curve = P.ParametricFunction(orbit, t_range=(0., math.tau), color=GOLD, stroke_width=4, key="orbit")
    curve.node.trim_end = t / math.tau
    marker = P.Dot(orbit(t), radius=.087, color=INK, key="tracer")
    s.add(clock, field.shift(center), curve.shift(center), arrow.shift(center), marker.shift(center))

    def put(mark, x, y):
        mark.node.translation = (x, y, 0.)
        s.add(mark)

    def text(title, y, size=29, color=MUTE):
        put(P.Text(title, font_size=size, color=color), 3.62, y)

    text("A breathing orbit", 2.88, 45, INK)
    text("rotation   +   radial motion", 1.98)
    put(P.MathTex(r"v = (-y,x) + a\,(x,y)", font_size=47, color=INK), 3.62, 1.22)
    coefficient = P.MathTex(rf"a = {gain:g}\cos\theta =", font_size=39, color=INK)
    reading = P.DecimalNumber(a, value_range=(-1, 1), include_sign=True, font_size=40,
                              color=GOLD, key="coefficient")
    s.add(P.VGroup(coefficient, reading).arrange(P.RIGHT, buff=.18).move_to((3.62, .22, 0)))
    put(P.Line((1.65, -.48, 0), (5.59, -.48, 0), stroke_width=3, color=MUTE), 0., 0.)
    put(P.Line((3.62, -.59, 0), (3.62, -.37, 0), stroke_width=3, color=INK), 0., 0.)
    put(P.Dot(radius=.088, color=GOLD), 3.62 + 3.94*a, -.48)
    for name, x in (("inward", 1.65), ("outward", 5.59)):
        put(P.Text(name, font_size=25, color=MUTE), x, -.98)
    put(P.MathTex(rf"r(\theta) = r(0)\,e^{{{gain:g}\sin\theta}}", font_size=43, color=INK), 3.62, -2.11)
    put(P.MathTex(r"r(2\pi) = r(0)", font_size=46, color=GOLD), 3.62, -2.96)
    s.timeline = P.Sequential(clock.animate(rate_func=P.linear, run_time=seconds).set_value(math.tau), P.Wait(.65))
    return s


if __name__ == "__main__":
    P.run(build())
