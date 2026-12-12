"""Which nodes the SDK's morph classes write, and what a read of the source and target
handles gives frame by frame: ReplacementTransform, TransformFromCopy, ClockwiseTransform on
the scene of start_reads.py (10 fps, run_time 0.3), built with to_wire and evaluated with
the timeline tests' wire model. Each line: case, then per frame the source's and the
target's centre and fill opacity as a read of the handle gives them (its node's
translation, scale and fill opacity), then every (node key, property) with a track."""
from palladion import Square, Circle
from palladion.morph.transform import ReplacementTransform
from palladion.morph.kin import TransformFromCopy, ClockwiseTransform
from palladion.theme import constants as C
from palladion.timeline.tests.test_animate import P, played
NAMES = {v: k for k, v in vars(P).items() if not k.startswith("_") and isinstance(v, int)}


def fbP_name(q):
    return NAMES.get(q, q)


for cls in (ReplacementTransform, TransformFromCopy, ClockwiseTransform):
    a = Square(side_length=2, fill_opacity=1).shift(C.LEFT * 3)
    b = Circle(fill_opacity=0.5).shift(C.RIGHT * 3)
    a.node.key, b.node.key = "src", "tgt"
    pl = played([a], cls(a, b, run_time=0.3), fps=10, keys=["t"]).watch(a, b)
    rows = []
    for f in range(4):
        r = []
        for h in (a, b):
            p = pl.points(h, f)
            c = tuple(round(float(x), 3) for x in (p.min(axis=0) + p.max(axis=0)) / 2)
            r.append((c, round(pl.prop(h, P.FillOpacity, f)[0], 3)))
        rows.append((f, *r))
    tracked = sorted({(pl.model.keys[n], fbP_name(q)) for n, q in pl.model.tracks})
    print(cls.__name__, rows, "tracks on:", tracked)
