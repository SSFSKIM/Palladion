import sys
sys.path.insert(0, "python")
import palladion.timeline.compile as C
import palladion.timeline.presence as PR
from palladion.timeline.tests import arms as A
real = PR.PresenceMixin.presence
got = {}
def presence(self):
    real(self)
    if getattr(self, "arm", None) is A.MODEL:
        v = self.model_verdicts
        got["stop"] = v.stop if v else "none"
        got["steps"] = [(s.kind, s.edge, sorted({type(x).__name__ for x in s.play}), [n.key for n in s.drawn]) for s in v.steps] if v and not v.stop else None
PR.PresenceMixin.presence = presence
from palladion import RIGHT, RegularPolygon, Square, TransformMatchingShapes, Triangle, VGroup
from palladion.timeline import Scene, Sequential, Wait
s, t = Square(), Triangle()
s.node.key, t.node.key = "s_", "tri"
a, b = VGroup(s, t), VGroup(Square(2.0), RegularPolygon(5))
b[0].node.key, b[1].node.key = "b0", "b1"
sc = Scene(fps=30); sc.add(a, b[1])
sc.timeline = Sequential(b[1].animate(run_time=1/30).shift(RIGHT), b[1].animate(run_time=1/30).shift(-RIGHT),
                         TransformMatchingShapes(a, b, key_map={t: b[1]}, key="t"), Wait(1/30))
sc.to_wire(); C.wire(sc, A.MODEL)
print("stop", got.get("stop"))
for st in got.get("steps") or []: print(st)
