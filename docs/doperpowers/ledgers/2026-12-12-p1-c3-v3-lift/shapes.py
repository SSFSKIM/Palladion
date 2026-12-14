"""Scratch: the silent remover's hits under the census's predicate (whole or partial handle
hidden, any position), each case by the cut's shape: fires, or why it is left silent."""
import collections, json, os, sys
from pathlib import Path
import palladion.timeline.presence as PR
from palladion.timeline.animation import Parallel, Sequential, played
from palladion.core.nodes import ExprPath, Path as PPath
from palladion.mobject.handle import family_nodes
from palladion.timeline.tests import base_outcomes as B
from palladion.timeline.tests.listcensus import natives as N

SHAPE = {}

def classify(self):
    root = self.root_item
    def of(item, name):
        only = self.presence_methods.get(id(item))
        return getattr(item, name)() if only is None or name in only else []
    on = {id(c) for c in self.core.root.children if id(c) in self.present}
    for item, *_ in self.presence_items:
        for h in [*of(item, "introduces"), *(h for h, _ in of(item, "introduces_at_end")), *(h for h, _ in of(item, "replaces"))]:
            on.update(id(n) for n in family_nodes([h], "x"))
    def shown(n, stood):
        while n is not None and n is not self.core.root:
            if id(n) in on or id(n) in stood: return True
            n = n.parent
        return False
    def where(x):
        """'root' | 'parallel' (member of an unanchored root Parallel) | 'deeper' | 'wrapper' | 'anchored'"""
        if root is None or not isinstance(root, Sequential): return "deeper"
        kids = list(root.items)
        path = [x]
        while not any(path[-1] is c for c in kids):
            pl = self.places.get(id(path[-1]))
            if pl is None or pl.parent is None: return "deeper"
            path.append(pl.parent)
        top = path[-1]
        if played(top) is not top: return "wrapper"
        if any(getattr(p, "_at", None) is not None or getattr(p, "_until", None) is not None for p in path): return "anchored"
        if len(path) == 1: return "root"
        if len(path) == 2 and isinstance(top, Parallel): return "parallel"
        return "deeper"
    for item, *_ in self.presence_items:
        if getattr(item, "length", None) == ("fixed", 0): continue
        stood = {id(n) for n in family_nodes([s for _, s in of(item, "replaces")], "x")}
        for h in of(item, "removes"):
            geo = [n for t in family_nodes([h], "x") for n in PR._subtree(t) if isinstance(n, (PPath, ExprPath)) and len(n.points) > 0]
            hid = [n for n in geo if not shown(n, stood)]
            if not hid: continue
            if len(hid) < len(geo):
                return "partly shown"
            ids = set()
            for x in hid:
                while x is not None and x is not self.core.root:
                    ids.add(id(x)); x = x.parent
            acts = [w for (nid, _), ws in self.leaf_writers.items() if nid in ids for w in ws]
            acts += [it for it in self.items if getattr(it, "mobjects", None) and any(id(n) in ids for t in family_nodes(list(it.mobjects), "x") for n in PR._subtree(t))]
            places = {where(item)} | {where(w) for w in acts if not (self._before(item, w))}
            for kind in ("wrapper", "anchored", "deeper", "parallel"):
                if kind in places:
                    return f"a play {('in a ' + kind) if kind in ('wrapper',) else ('anchored' if kind == 'anchored' else ('nested deeper' if kind == 'deeper' else 'a member of a root Parallel'))}"
            return "fires"
    return None

real = PR.PresenceMixin._silent_removers
def spy(self):
    SHAPE["v"] = classify(self)
    real(self)
PR.PresenceMixin._silent_removers = spy

def run(fn):
    SHAPE.clear()
    try:
        fn(); out = "built"
    except PR.SilentRemover: out = "silent-refused"
    except Exception as e: out = "refused:" + type(e).__name__
    return SHAPE.get("v"), out

os.chdir(sys.argv[2])
moved = json.load(open(sys.argv[3]))["solved"]
src = B.sources()
corpus = {}
for n in moved:
    corpus[n] = run(lambda: exec(compile(src[n]["source"], f"<{n}>", "exec"), {}) or None) if False else None
    ns = {}
    def f():
        exec(compile(src[n]["source"], f"<{n}>", "exec"), ns); ns["s"].to_wire()
    corpus[n] = run(f)
nat = {}
for name in N.CASES:
    for kind in N.KINDS:
        def g():
            N.native_scene(name, kind).to_wire()
        # only the natives that built before the head (the 982): the detector ran on those
        nat[f"{name}:{kind}"] = run(g)
json.dump({"corpus": corpus, "natives": nat}, open(sys.argv[1], "w"), indent=1)
print("corpus", collections.Counter(v[0] for v in corpus.values()), collections.Counter(v[1] for v in corpus.values()))
print("natives", collections.Counter(v[0] for v in nat.values() if v[0]), collections.Counter(v[1] for v in nat.values()))
