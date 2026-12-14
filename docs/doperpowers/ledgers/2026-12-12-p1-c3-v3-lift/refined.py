"""Refined silent-remover census over the pinned corpus (base_outcomes.sources) and the natives.
A flagged node: a leaf of a remover subject's family that draws (not `_draws_nothing`, no
children), none of whose ancestors-or-self is on the scene at the start or introduced (any
introduces / introduces_at_end / replaces handle) anywhere, nor a source the same item's
own replacement stand draws (a TransformMatchingShapes' matched parts)."""
import json, os, sys, collections
from pathlib import Path
import palladion.timeline.compile as C
from palladion.timeline.compile import _draws_nothing
from palladion.mobject.handle import family_nodes
from palladion.timeline.presence import _name

ROOT = Path.cwd()  # run from a checkout's root
HITS: list = []
COARSE: list = []

def detect(self):
    def of(item, name):
        only = self.presence_methods.get(id(item))
        return getattr(item, name)() if only is None or name in only else []
    on, stood = set(), set()
    for c in self.core.root.children:
        if id(c) in self.present:
            on.add(id(c))
    for item, *_ in self.presence_items:
        for h in list(of(item, "introduces")) + [h for h, _ in of(item, "introduces_at_end")] + [h for h, _ in of(item, "replaces")]:
            for n in family_nodes([h], type(item).__name__):
                on.add(id(n))
    out, coarse = [], []
    for item, *_ in self.presence_items:
        stood = {id(n) for _, src in of(item, "replaces") for n in family_nodes([src], type(item).__name__)}
        for h in of(item, "removes"):
            for n in family_nodes([h], type(item).__name__):
                x, seen, by_stand = n, False, False
                while x is not None and x is not self.core.root:
                    if id(x) in on: seen = True; break
                    if id(x) in stood: by_stand = True
                    x = x.parent
                if seen: continue
                coarse.append(type(item).__name__)
                if by_stand or n.children or _draws_nothing(n): continue
                out.append((type(item).__name__, _name(n)))
    return out, coarse

real = C.Compiler.never_on_screen
def spy(self):
    real(self)
    h, c = detect(self)
    HITS.append(h); COARSE.append(c)
C.Compiler.never_on_screen = spy

def run(label, fn):
    HITS.clear(); COARSE.clear()
    try:
        fn(); res = "built"
    except Exception as e:
        res = "refused:" + type(e).__name__
    fine = [x for h in HITS for x in h]; coarse = [x for c in COARSE for x in c]
    return {"label": label, "outcome": res, "fine": fine, "coarse": coarse}

if __name__ == "__main__":
    from palladion.timeline.tests import base_outcomes as B
    os.chdir(ROOT)
    rows = []
    for name, row in B.sources().items():
        rows.append(run(name, lambda: B.outcome(name, row)))
    from palladion.timeline.tests.listcensus import natives as N
    for name in N.CASES:
        for kind in N.KINDS:
            def f():
                s = N.native_scene(name, kind); s.to_wire()
            rows.append(run(f"native:{name}:{kind}", f))
    Path(sys.argv[1]).write_text("\n".join(json.dumps(r) for r in rows) + "\n")
