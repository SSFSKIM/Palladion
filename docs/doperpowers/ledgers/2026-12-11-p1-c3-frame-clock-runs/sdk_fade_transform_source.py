"""What a read of FadeTransform's source gives in the SDK's build, frame by frame: the
scene of C3's fade_transform_target.py (10 fps, run_time 0.3), built with to_wire and
evaluated with the timeline tests' wire model (`test_animate.Played`). Each line: frame,
then for the source and the target, the centre of the points' box under the evaluated
transform, the node opacity, and the fill and stroke opacity."""
import numpy as np
from palladion import Square, Circle
from palladion.animation import FadeTransform
from palladion.theme import constants as C
from palladion.timeline.tests.test_animate import P, played

a = Square(fill_opacity=1).shift(C.LEFT * 3)
b = Circle(fill_opacity=0.5).shift(C.RIGHT * 3)
a.node.key, b.node.key = "src", "tgt"
pl = played([a], FadeTransform(a, b, run_time=0.3), fps=10, keys=["ft"])
pl.watch(a, b)
print("spans", pl.spans, "labels", pl.model.labels)


def row(h, f):
    p = pl.points(h, f)
    c = tuple(round(float(x), 4) for x in (p.min(axis=0) + p.max(axis=0)) / 2)
    return (c, round(pl.prop(h, P.Opacity, f)[0], 3), round(pl.prop(h, P.FillOpacity, f)[0], 3),
            round(pl.prop(h, P.StrokeOpacity, f)[0], 3))


for f in range(0, 4):
    print("frame", f, "src", *row(a, f), "| tgt", *row(b, f))
print("clips on src:", {p: [c.kind for c in pl.model.clips(pl.index(a), p)] for p in
                        (P.Translation, P.Scale, P.Opacity)})
