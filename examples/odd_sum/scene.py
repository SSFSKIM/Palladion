"""The first n odd numbers tile an n-by-n square.

Change n between 3 and 6 or the size of the formula. The TeX page
is bound once; both edits work without an installed TeX toolchain.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion_materializer.blobstore import BlobStore  # noqa: E402

INK, GOLD, BLUE = "#f7f5ef", "#ffbc65", "#55bbdc"


def build(*, n=5, size=54):
    s = P.Scene(fps=30)
    s.lock_dir = Path(__file__).with_suffix(".lock")
    s.blob_store = BlobStore(Path(__file__).with_name("ink"))
    identity = P.MathTex(r"\sum_{k=1}^{n}\odd{k}=n^2", engine="tex",
                         tex_template=r"\newcommand{\odd}[1]{(2#1-1)}",
                         font_size=size, color=INK, key="identity")
    s.materialize_tex(identity)
    identity.move_to((3.1, .65, 0))
    half = float(identity.width) / 2
    # Keep the divider aligned with the sum unless the ink needs more space.
    y = min(-.74, .65 - float(identity.height) / 2 - .24)
    rule = P.Line((3.1-half, y, 0), (3.1+half, y, 0), color=INK, stroke_width=2, key="rule")
    s.add(P.Text("Odd numbers build a square", font_size=44, color=INK).move_to(3.34 * P.UP))

    # Outline the destination so the first layer already has a scale.
    s.add(P.Square(side_length=4.86, color="#39505e", stroke_width=2)
          .move_to((-3.55, -.36, 0)))
    pitch = 4.8 / n
    beats = []
    for k in range(1, n+1):
        color = BLUE if k % 2 else GOLD
        # Trace the top row, then the new column without counting the corner twice.
        border = [(i, k-1) for i in range(k)] + [(k-1, j) for j in reversed(range(k-1))]
        layer = P.VGroup(*(P.Square(side_length=.94*pitch, fill_opacity=1, stroke_width=0,
                                    color=color, key=f"cell{i}_{j}")
                           .move_to((-5.95 + (i+.5)*pitch, -2.76 + (j+.5)*pitch, 0))
                           for i, j in border))
        term = P.MathTex(("+" if k > 1 else "") + str(2*k-1), font_size=43, color=color)
        term.move_to((3.1 + (k-(n+1)/2)*1.05, -1.55, 0))
        beats.extend([P.Parallel(P.FadeIn(layer, run_time=.72, lag_ratio=.13, key=f"layer{k}"),
                                 P.FadeIn(term, run_time=.36)), P.Wait(.18)])

    result = P.MathTex(rf"= {n}^2 = {n*n}", font_size=50, color=INK).move_to((3.1, -2.42, 0))
    s.timeline = P.Sequential(
        P.Parallel(P.Sequential(*beats), P.Sequential(P.Write(identity, run_time=1.45),
                                                      P.Create(rule, run_time=.35))),
        P.FadeIn(result, run_time=.4), P.Wait(1.2))
    return s


if __name__ == "__main__":
    P.run(build())
