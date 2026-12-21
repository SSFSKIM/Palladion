"""Follow a cell, not the outline of the digit it started with.

The marker is attached before any transform. Row actions move the held
result; an independent copy at right keeps its original value and pose.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402

INK, FOCUS, GUIDE = "#f7f5ef", "#399dc8", "#db8635"


def build(*, edits=("108", "5", "4"), shift=.52):
    s = P.Scene(fps=30)
    matrix = P.Matrix([[1, 4, 2], [6, 2, 9], [8, 3, 1]], h_buff=1.75, v_buff=1.35,
                      bracket_h_buff=.95, bracket_v_buff=.65, key="matrix").shift(1.4 * P.LEFT)
    cell = matrix.get_entries()[0].set_color(FOCUS)
    row = matrix.get_rows()[0]
    saved = cell.copy().move_to((3.95, 0, 0)).set_color(INK)
    marker = P.Dot(radius=.066, color=GUIDE, key="marker")
    marker.next_to(cell.attachment, P.DOWN, buff=.14)
    s.add(matrix, marker, saved,
          P.Text("One cell, three edits", color=INK, font_size=37).move_to((-1.4, 2.98, 0)),
          P.Text("Saved copy", color=INK, font_size=31).move_to((3.95, .95, 0)),
          P.Line((2.1, 2., 0), (2.1, -2., 0), color="#536177", stroke_width=2))

    def target(value, offset):
        return P.MathTex(value, color=FOCUS).move_to(cell.get_center() + offset)

    s.timeline = P.Sequential(
        P.Wait(.5),
        P.Transform(cell, target(edits[0], .18 * P.LEFT + .32 * P.UP), key="expand", run_time=1.3, lag_ratio=.5),
        P.Wait(.25), row.animate.shift(shift * P.RIGHT), P.Wait(.25),
        P.Transform(cell, target(edits[1], shift * P.RIGHT), key="reduce", lag_ratio=.5),
        P.Wait(.25), row.animate.shift(shift * P.LEFT), P.Wait(.25),
        P.Transform(cell, target(edits[2], P.ORIGIN), key="finish"), P.Wait(.6))
    return s


if __name__ == "__main__":
    P.run(build())
