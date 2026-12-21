"""Each horizontal slice slides without changing its length.

Change shear to .25. The area label can then stay beside the picture
instead of waiting below the sweep, without moving it by hand.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.rate import smoothstep  # noqa: E402

INK, GOLD, BLUE = "#f7f5ef", "#ffbc65", "#55bbdc"


def build(*, shear=1.4):
    s = P.Scene(fps=30)
    # Measure x and y from the bottom left. The extent comes from
    # the four corners; the build can enclose these over a whole sweep.
    slope = P.ValueTracker(0., key="slope")
    dx = 3 * slope.value
    panel = P.Polygon((-4, -1.5, 0), (0, -1.5, 0), (dx, 1.5, 0), (dx-4, 1.5, 0),
                      color=BLUE, fill_opacity=.28, key="panel")
    slices = [P.Line((-4, y, 0), (0, y, 0), color=GOLD if y == 0 else BLUE,
                     stroke_width=5 if y == 0 else 1.5, key="section" if y == 0 else None)
              for y in (i/4 for i in range(-5, 6))]
    badge = P.Rectangle(width=3.5, height=.83, fill_opacity=1., fill_color="#112531",
                        stroke_width=2, color=GOLD, key="badge")
    P.avoid(badge, panel, candidates=[(3.15, 0), (3.15, -2.25)], clearance=.16)
    value = P.MathTex(r"A = 4 \times 3 = 12", font_size=40, color=INK, key="area")
    value.node.translation = tuple(badge.live.get_center())
    s.add(slope, P.Text("A shear preserves area", font_size=43, color=INK).move_to((0, 3.31, 0)),
          P.MathTex(rf"(x,y)\mapsto (x+{shear:g}\,y, y)", font_size=41, color=INK).move_to((0, 2.38, 0)),
          panel, *slices, badge, value,
          P.MathTex("4", font_size=41, color=INK).move_to((-2, -1.93, 0)),
          P.Line((-4.36, -1.5, 0), (-4.36, 1.5, 0), color=INK, stroke_width=2),
          P.MathTex("3", font_size=41, color=INK).move_to((-4.68, 0, 0)))

    def slide(factor, key):
        timing = dict(run_time=1.8, rate_func=smoothstep)
        return P.Parallel(slope.animate(**timing).increment_value(factor),
                          P.MatrixTransform([[1, factor], [0, 1]], P.VGroup(*slices),
                                            about_point=(0, -1.5, 0), key=key, **timing))

    s.timeline = P.Sequential(P.Wait(.6), slide(shear, "shear"), P.Wait(1.), slide(-shear, "restore"),
                              P.Rechoose(badge, run_time=.7, key="place"), P.Wait(.75))
    return s


if __name__ == "__main__":
    P.run(build())
