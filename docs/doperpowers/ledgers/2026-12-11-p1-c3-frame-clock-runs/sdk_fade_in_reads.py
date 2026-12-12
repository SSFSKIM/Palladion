"""Which property the SDK's FadeIn writes, and what a read of the subject's fill opacity (what
`get_fill_opacity()` reads live: FillOpacity) gives frame by frame, against the node opacity:
10 fps, run_time 0.3, built with to_wire and evaluated with the timeline tests' wire model.
Pair with start_reads.out's FadeIn line (Manim reads fill opacity 0, 0.154, 0.846, 1.0)."""
from palladion import Square
from palladion.animation import FadeIn
from palladion.timeline.tests.test_animate import P, played

NAMES = {v: k for k, v in vars(P).items() if not k.startswith("_") and isinstance(v, int)}
a = Square(side_length=2, fill_opacity=1)
a.node.key = "sq"
print("live read:", repr(a.live.get_fill_opacity()))
pl = played([a], FadeIn(a, run_time=0.3), fps=10, keys=["f"]).watch(a)
print("tracks:", sorted((pl.model.keys[n], NAMES.get(q, q)) for n, q in pl.model.tracks))
for f in range(4):
    print("frame", f, "fill_opacity", round(pl.prop(a, P.FillOpacity, f)[0], 3),
          "node opacity", round(pl.prop(a, P.Opacity, f)[0], 3))
