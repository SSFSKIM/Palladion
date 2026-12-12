"""TransformMatchingShapes in the SDK, on tms_reads.py's scene (10 fps, run_time 0.3): what a
read of each member's own node gives frame by frame (centre of its transformed points, node
opacity), and every (node key, property) with a track. Built with to_wire and evaluated
with the timeline tests' wire model."""
from palladion import Square, Circle, Triangle, VGroup
from palladion.morph.matching import TransformMatchingShapes
from palladion.theme import constants as C
from palladion.timeline.tests.test_animate import P, played

NAMES = {v: k for k, v in vars(P).items() if not k.startswith("_") and isinstance(v, int)}
s0, s1 = Square(side_length=2, fill_opacity=1).shift(C.LEFT * 3), Circle(fill_opacity=1).shift(C.LEFT * 3 + C.DOWN * 2)
t0, t1 = Square(side_length=2, fill_opacity=0.5).shift(C.RIGHT * 3), Triangle(fill_opacity=0.5).shift(C.RIGHT * 3 + C.DOWN * 2)
for h, k in ((s0, "s.square"), (s1, "s.circle"), (t0, "t.square"), (t1, "t.triangle")):
    h.node.key = k
s, t = VGroup(s0, s1), VGroup(t0, t1)

pl = played([s0, s1], TransformMatchingShapes(s, t, run_time=0.3), fps=10, keys=["k"]).watch(s0, s1, t0, t1)
print("tracks:", sorted((pl.model.keys[n], NAMES.get(q, q)) for n, q in pl.model.tracks))
for h, k in ((s0, "source matched (square)"), (s1, "source unmatched (circle)"),
             (t0, "target matched (square)"), (t1, "target unmatched (triangle)")):
    rows = []
    for f in range(4):
        p = pl.points(h, f)
        rows.append((f, tuple(round(float(x), 3) for x in (p.min(axis=0) + p.max(axis=0)) / 2),
                     round(pl.prop(h, P.Opacity, f)[0], 3)))
    print(k, rows)
