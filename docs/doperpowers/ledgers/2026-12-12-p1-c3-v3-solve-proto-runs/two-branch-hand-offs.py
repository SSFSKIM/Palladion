"""Two hand-offs in different branches of a Parallel that Manim would take on one tick (C3 V3,
the route's third read). At 30 fps, `Succession(Wait(.52), FadeIn(x, run_time=.48))` and
`Succession(Wait(.501), FadeIn(y, run_time=.51))` beside `Wait(2)` and a 2 s
`ReplacementTransform(a, b)` with `a` on scene. The pinned release takes both hand-offs on
frame 16, in the order the play lists the two Successions (both orders run)
(`two-branch-hand-offs-release.out`, V10's run through a real Scene of Manim CE 0.20.1).
`Succession.clock` puts y's run (1.011 s) on N = round(30.33) = 30 frames, so y's hand-off is
the first i with i / 30 * 1.011 >= .501, frame 15, and x's is 16: Palladion draws y from frame
15, one frame before the release, and the solved route orders y's set-up first, by its
solved time (this run lists x's Succession first).

Prints, per checkout and route: the plays `scenelist.from_timeline` makes of the timeline, the
frames each FadeIn is drawn over (its interval in the built wire, solved by `pld-ir solve`),
and the model's order of the two set-ups (or its stop). Run from a checkout's root, under
tools/env, with PALLADION_PLD_IR naming a built pld-ir:
    python3 two-branch-hand-offs.py [--hide-solver]
"""

import json
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, "python")
import palladion as P  # noqa: E402
from palladion import timeline as TL  # noqa: E402
from palladion.timeline import compile as C  # noqa: E402
from palladion.timeline import scenelist as SL  # noqa: E402
from palladion.timeline.composition import Succession  # noqa: E402

hide = "--hide-solver" in sys.argv
if hide:
    try:
        from palladion.timeline import solve
        solve.tool = lambda: None
    except ImportError:  # trunk: no solve module, so no solver to hide
        pass

s = TL.Scene(fps=30)
a, b, x, y = P.Square(key="a"), P.Circle(key="b"), P.Dot(key="x"), P.Star(key="y")
s.add(a)
fx, fy = P.FadeIn(x, run_time=.48), P.FadeIn(y, run_time=.51)
s.timeline = TL.Parallel(Succession(TL.Wait(.52), fx), Succession(TL.Wait(.501), fy), TL.Wait(2),
                         P.ReplacementTransform(a, b, run_time=2))
got: dict = {}
real = C.Compiler.presence


def presence(self):
    real(self)
    ivs = self.core._intervals
    got["index"] = {n: ivs.index(self.intervals[id(it)]) for n, it in (("x", fx), ("y", fy))}
    v = self.model_verdicts
    got["route"] = getattr(self, "order_route", "(trunk: no route)")
    got["stop"] = None if v is None else v.stop
    name = {id(fx): "FadeIn(x)", id(fy): "FadeIn(y)"}
    got["steps"] = None if v is None else [
        (st.kind, name.get(id(st.item), type(st.item).__name__), st.edge) for st in v.steps
        if st.kind == "frame" or id(st.item) in name]
    try:
        got["plays"] = _shape(SL.from_timeline(self.root_item, self.core.frame))
    except Exception as e:  # noqa: BLE001 (its signature is the checkout's)
        got["plays"] = f"(not read: {type(e).__name__})"


def _shape(n):
    """A play description as text: Par(...), Seq(...), Play[its animations' classes]."""
    if hasattr(n, "animations"):
        return "Play[" + ", ".join(type(a).__name__ for a in n.animations) + "]"
    return f"{type(n).__name__}(" + ", ".join(_shape(c) for c in n.children) + ")"


C.Compiler.presence = presence
wire = s.to_wire()
with tempfile.TemporaryDirectory() as d:
    p = os.path.join(d, "s.wire")
    open(p, "wb").write(wire)
    out = subprocess.run([os.environ["PALLADION_PLD_IR"], "solve", p], capture_output=True, text=True, check=True)
frames = json.loads(out.stdout.strip().splitlines()[-1])["intervals"]
got["drawn"] = {n: frames[i] for n, i in got.pop("index").items()}
print(json.dumps({"hide_solver": hide, **got}, indent=1, default=str))
