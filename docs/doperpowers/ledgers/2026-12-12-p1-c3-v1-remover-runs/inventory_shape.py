"""S07_Inventory.py:92's play, built by hand (the repository has no translator for the owner's scripts):
seven pairs, each an AnimationGroup(run_time=per) of two Successions that end in FadeOut, inside a
Succession of run_time span, beside two ValueTracker animates; span 7.72 s, per = span / 7 (V10's record
of that play). Argument 1 is the clock: "manim" builds Scene(frame_clock="manim") (part 1's branch only),
"exact" the default clock. Prints the refusal verbatim (its type, its args, where it is raised), or each
FadeOut's dot and the clips the compile wrote on it, each on the item whose interval it occupies."""
import sys
import traceback
import palladion as P
from palladion import timeline as TL
from palladion.timeline import compile as C

clock = sys.argv[1]
span = 7.72
per = span / 7
s = TL.Scene(fps=30, frame_clock="manim") if clock == "manim" else TL.Scene(fps=30)
bid, ask = P.Square(side_length=0.4).move_to(2 * P.LEFT), P.Square(side_length=0.4).move_to(2 * P.RIGHT)
earn, pt = P.ValueTracker(0), P.ValueTracker(0)
s.add(bid, ask)
pairs, dots = [], []
for k in range(7):
    sd = P.Dot(radius=0.11).move_to([-6.4, 2.7, 0])
    bd = P.Dot(radius=0.11).move_to([0.9, 2.7, 0])
    sd.node.key, bd.node.key = f"sd{k}", f"bd{k}"
    dots += [sd, bd]
    pairs.append(P.AnimationGroup(
        P.Succession(sd.animate(run_time=per * 0.55).move_to(bid.get_left() + P.LEFT * 0.15), P.FadeOut(sd, run_time=per * 0.25)),
        P.Succession(TL.Wait(per * 0.15), bd.animate(run_time=per * 0.5).move_to(ask.get_right() + P.RIGHT * 0.15),
                     P.FadeOut(bd, run_time=per * 0.2)),
        run_time=per))
s.timeline = TL.Sequential(TL.Parallel(earn.animate(rate_func=P.linear, run_time=span).set_value(1500),
                                       pt.animate(rate_func=P.linear, run_time=span).set_value(3.0),
                                       P.Succession(*pairs, run_time=span)))
seen = {}
init = C.Compiler.__init__


def spy(self, *a, **kw):
    init(self, *a, **kw)
    seen["c"] = self


C.Compiler.__init__ = spy
print("clock", clock)
try:
    w = s.to_wire()
except Exception as e:
    print("refused:", type(e).__module__ + "." + type(e).__qualname__)
    print("code:", getattr(e, "code", None))
    print("text:")
    print(str(e))
    tb = traceback.extract_tb(e.__traceback__)[-1]
    print(f"raised at: {tb.filename.split('python/palladion/')[-1]}:{tb.lineno} in {tb.name}")
    sys.exit(0)
print("built:", len(w), "bytes")
c = seen["c"]
f = c.core.frame
owner = {id(c.intervals[id(it)]): it for it in c.items if id(it) in c.intervals}
for d in dots:
    n = d.node
    names = type(n)._prop_names()
    print(f"{n.key}:")
    for cl in n.clips():
        it = owner.get(id(cl.interval))
        fl = c.fixed_flicks.get(id(cl.interval))
        where = f"{type(it).__name__} at {C._line(it)}" if it is not None else cl.interval.label or "an interval of its own"
        print(f"  {names[cl.prop.pid]}: {cl.kind}, start {cl.start!r}, end {cl.end!r}, release {cl.release}, "
              f"on {where}" + (f", {fl // f} frames" if fl is not None else ", length solved"))
hidden = [x.key for x in c.core.root.children if x.key and ".restore" in x.key]
print("hidden restore trackers:", len(hidden), hidden)
