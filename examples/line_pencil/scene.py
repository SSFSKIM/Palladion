"""One line for every direction through a fixed point. Their coefficients lie on a line."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.chart import LineChart, ScatterPlot  # noqa: E402


def build(*, through=(4, 6), seconds=2.5):
    x0, y0 = through
    s = P.Scene(fps=30)
    slopes = ({"A": -1., "B": .5, "C": 1.25},
              {"C": .25, "A": -.25, "B": 1.25},
              {"B": .75, "C": -1., "A": .5})

    def coefficients(rows):
        return {k: (m, y0 - x0*m) for k, m in rows.items()}

    def lines(rows):
        return {k: [(x, m*x + b) for x in (0, 8)] for k, (m, b) in coefficients(rows).items()}

    width = 4.45
    lhs = LineChart(*map(lines, slopes), key="graph", width=width, height=4.3)
    rhs = ScatterPlot(*map(coefficients, slopes), key="space", width=width, height=4.3)
    ink, mute = "#efefef", "#bdbdbd"

    def label(text, x, y, size):
        return P.Text(text, color=ink, font_size=size).move_to((x, y, 0))

    span = width + lhs.right_margin + rhs.left_margin + .54
    left = (lhs.left_margin - rhs.right_margin - span) / 2
    right = left + span
    s.add(label("Each line is also a point", 0, 3.38, 43))
    for x, chart, caption, axis, ordinate, formula in (
        (left, lhs, f"Lines through ({x0}, {y0})", "x", "y", "y=mx+b"),
        (right, rhs, "Slope and intercept", "m", "b", f"b={y0}-{x0}m"),
    ):
        chart.shift((x, -.12, 0))
        s.add(label(caption, x, 2.52, 30),
              P.MathTex(ordinate, color=mute, font_size=32).move_to((x-width/2-.37, 2.42, 0)),
              P.MathTex(axis, color=mute, font_size=32).move_to((x, -3.02, 0)),
              P.MathTex(formula, color=ink, font_size=42).move_to((x, -3.55, 0)))

    def dual(m):
        return rhs.c2p(m, y0 - x0*m)

    values = [m for row in slopes for m in row.values()]
    s.add(lhs, P.Circle(key="common", radius=.115, stroke_width=2.2, color=ink).move_to(lhs.c2p(x0, y0)))
    s.add(P.Line(dual(min(values)), dual(max(values)), key="dual", color=mute, stroke_width=2), rhs)

    def change():
        return P.Parallel(lhs.advance(run_time=seconds), rhs.advance(run_time=seconds))

    s.timeline = P.Sequential(P.Wait(1), change(), P.Wait(.8), change(), P.Wait(1.2))
    return s


if __name__ == "__main__":
    P.run(build())
