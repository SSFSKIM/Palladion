"""The SDK's side of cause C's toys: what the tree draws, and what the model's arm draws, after
the last play (engine-free: `listdiff.Read` over the wire). Run from a worktree's root through
its tools/env."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cases import CASES
import palladion.timeline as TL
from palladion import Square, Circle, Triangle, Star, Dot, RegularPolygon, VGroup, FadeIn, ReplacementTransform, Sequential
from palladion.timeline.tests import arms as A, listdiff as LD
from palladion.timeline.tests.wiremodel import Model
SH = [Square, Circle, Triangle, Star, Dot, RegularPolygon]
for name, leaves, groups, adds, steps in CASES:
    def build():
        objs = {n: SH[i % len(SH)](key=n) for i, n in enumerate(leaves)}
        for g, ms in groups: objs[g] = VGroup(*(objs[m] for m in ms))
        s = TL.Scene(fps=30); s.add(*(objs[x] for x in adds))
        s.timeline = Sequential(*(FadeIn(objs[st[1]]) if st[0] == "FadeIn" else ReplacementTransform(objs[st[1]], objs[st[2]]) for st in steps))
        return s
    row = []
    for arm in (None, A.MODEL):
        s = build()
        try:
            m = Model(s._to_wire(arm)); r = LD.Read(m, LD.solve(m, 30))
            row.append([k for k in r.drawn(r.end()) if k in leaves])
        except Exception as e:
            row.append(f"{type(e).__name__}: {str(e)[:120]}")
    print(f"{name}: tree {row[0]} model {row[1]}")
