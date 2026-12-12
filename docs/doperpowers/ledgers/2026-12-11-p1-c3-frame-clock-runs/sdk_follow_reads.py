"""Whether the SDK's live reads of a subject follow the animation's write, frame by frame:
a shifted FadeIn read with get_center(), GrowFromCenter and Create read with get_width(),
10 fps, run_time 0.3, as in start_reads.py (:3, :11, :5). The reads are what an updater's
trace records (`handle.live`); each is evaluated by the timeline tests' wire model."""
from palladion import Square
from palladion.animation import FadeIn, GrowFromCenter, Create
from palladion.mobject.animate import live
from palladion.theme import constants as C
from palladion.timeline.tests.test_animate import P, played

NAMES = {v: k for k, v in vars(P).items() if not k.startswith("_") and isinstance(v, int)}


def run(name, make, fill):
    a = Square(side_length=2, fill_opacity=fill)
    a.node.key = "sq"
    v = live(a)
    print(name, "center read:", repr(v.get_center()), "width read:", repr(v.get_width()))
    pl = played([a], make(a), fps=10, keys=["k"]).watch(a)
    print("  tracks:", sorted((pl.model.keys[n], NAMES.get(q, q)) for n, q in pl.model.tracks))
    for f in range(4):
        p = pl.points(a, f)
        c = tuple(round(float(x), 3) for x in (p.min(axis=0) + p.max(axis=0)) / 2)
        w = round(float(p.max(axis=0)[0] - p.min(axis=0)[0]), 3)
        print("  frame", f, "center (transform of base points)", c, "width", w)


run("FadeIn(shift=RIGHT)", lambda a: FadeIn(a, shift=C.RIGHT, run_time=0.3), 1)
run("GrowFromCenter", lambda a: GrowFromCenter(a, run_time=0.3), 1)
run("Create", lambda a: Create(a, run_time=0.3), 0)
