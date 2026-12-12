import sys
sys.path.insert(0, "python")
from palladion import RIGHT, RegularPolygon, Square, TransformMatchingShapes, Triangle, VGroup
from palladion.timeline import Scene, Sequential, Wait
s, t = Square(), Triangle()
s.node.key, t.node.key = "s_", "tri"
a, b = VGroup(s, t), VGroup(Square(2.0), RegularPolygon(5))
b[0].node.key, b[1].node.key = "b0", "b1"
tms = TransformMatchingShapes(a, b, key_map={t: b[1]}, key="t")
sc = Scene(fps=30); sc.add(a, b[1])
sc.timeline = Sequential(b[1].animate(run_time=1/30).shift(RIGHT), b[1].animate(run_time=1/30).shift(-RIGHT), tms, Wait(1/30))
w = sc.to_wire()
from palladion.timeline.tests.wiremodel import Model
m = Model(w)
print("keys:", sorted(k for k in m.keys if k))
for attr in ("morphs", "nodes"):
    print(attr, type(getattr(m, attr, None)))
comp = m.comp
print([n for n in dir(comp) if "orph" in n])
for i in range(comp.MorphsLength()):
    mo = comp.Morphs(i)
    print("morph", [n for n in dir(mo) if not n.startswith("_")][:30])
    print(" node", m.keys[mo.Node()] if hasattr(mo, "Node") else None,
          "sources", [m.keys[mo.Source(j)] for j in range(mo.SourceLength())],
          "targets", [m.keys[mo.Target(j)] for j in range(mo.TargetLength())])
