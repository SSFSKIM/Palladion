"""One term keeps its identity through a reorder, a merge and a split.

Change the two symbols or the duration of the sweep. The brace names
the original middle term once, before the first glyph is drawn.
"""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402

INK, STABLE, REPEATED = "#f1eee5", "#ffae75", "#79c6d8"


def build(*, repeat="x", stable="y", sweep=1.65, metric="arc_length"):
    s = P.Scene(fps=30)

    def equation(*parts):
        eq = P.MathTex(*parts, font_size=138, color=INK, glyph_trim_mode=metric)
        for term, text in zip(eq, parts):
            if text == stable:
                term.set_color(STABLE)
            elif text in (repeat, "2"):
                term.set_color(REPEATED)
        return eq.shift(.25 * P.UP)

    original = (repeat, "+", stable, "+", repeat)
    a = equation(*original)
    adjacent = equation(repeat, "+", repeat, "+", stable)
    collected = equation("2", repeat, "+", stable)
    # Give the longest split the same headroom even for wider letters.
    # For a chord of length d, an arc rises d/2 * tan(angle/4).
    restored = equation(*original)
    span = math.dist(collected[1].get_center(), restored[4].get_center())
    return_arc = -4 * math.atan2(2 * 1.25, span)
    brace = P.Brace(a[2].live, P.DOWN, buff=.18, color=STABLE, key="tracked")
    tag = P.Text("unchanged", font_size=30, color=INK, key="tag")
    tag.always.next_to(brace, P.DOWN, buff=.19)
    title = P.Text("Collecting like terms", font_size=48, color=INK, key="title")
    s.add(title.move_to(2.6 * P.UP))
    s.timeline = P.Sequential(
        P.Write(a, run_time=1.5, key="write"),
        P.FadeIn(brace, tag, run_time=.35),
        P.Wait(.4),
        P.TransformMatchingTex(a, adjacent, run_time=sweep, path_arc=2.65, key="sort"),
        P.Wait(.45),
        # Keep the plus next to the unchanged term.
        P.TransformMatchingTex(a, collected, term_pairs=[(3, 2)], run_time=1.45, path_arc=1.2, key="combine"),
        P.Wait(.8),
        P.TransformMatchingTex(a, restored, run_time=1.8, path_arc=return_arc, key="expand"),
        P.Wait(.65))
    return s


if __name__ == "__main__":
    P.run(build())
