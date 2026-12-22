"""At the origin a tangent curve and its tangent line have the same slope."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.core import Group  # noqa: E402
from palladion.mobject.owner import Owner  # noqa: E402

GOLD, BLUE, INK = "#ffbe68", "#45bde3", "#f7f5ef"


def build():
    s = P.Scene(fps=30)
    frame = s.camera.frame
    unit = frame.live.height / 8.
    plane = P.NumberPlane(background_line_style={"stroke_color": "#274057"},
                          axis_config={"stroke_color": "#577083"}, key="plane")
    for axis in (plane.x_axis, plane.y_axis):
        axis.add_numbers([1], font_size=32, color="#adbdce")
    extent = .51 * frame.live.width
    tangent = plane.plot(X.tan, x_range=(-extent, extent), color=GOLD, stroke_width=4, key="tangent")
    line = P.Line((-7, -7, 0), (7, 7, 0), color=BLUE, stroke_width=10, key="linear")
    for mark in (line, tangent):
        mark.node.stroke_scale = unit
    s.add(plane, line, tangent)

    # Counter-scale the annotation layer, not each piece of type.
    overlay = Owner(Group(key="overlay"))

    def screen(mark, x, y):
        mark.node.translation = (x, y, 0.)
        overlay.add(mark)

    x = 1.25
    screen(P.Dot(radius=.095, color=INK, key="sample"), x, X.tan(x * unit) / unit)
    screen(P.Rectangle(width=4.4, height=1.6, stroke_width=0, fill_opacity=1, color="#0b1824",
                       key="legend"), -4.42, 2.7)
    screen(P.MathTex(r"y=\tan x", font_size=41, color=GOLD), -5.43, 3.03)
    screen(P.MathTex(r"y=x", font_size=41, color=BLUE), -3.22, 3.03)
    screen(P.Text("Zoom", font_size=30, color=INK), -5.5, 2.33)
    screen(P.DecimalNumber(1./unit, value_range=(1, 1001), num_decimal_places=0, font_size=37,
                           unit=r"\times", edge_to_fix=P.ORIGIN, color=INK), -3.45, 2.33)

    overlay.node.scale = (unit, unit, 1.)
    overlay.node.stroke_scale = unit
    s.add(overlay)
    beats = [P.Wait(.6)]
    for _ in range(3):
        beats.extend([frame.animate(run_time=1.6, rate_func=P.smoothstep).scale(.1), P.Wait(.4)])
    s.timeline = P.Sequential(*beats, P.Wait(.6))
    return s


if __name__ == "__main__":
    P.run(build())
