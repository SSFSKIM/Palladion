"""C3 V1 M2: the cost of a read as a kernel leaf (a third leaf class). Two packages that differ only in a kernel leaf's class: N surfaces whose z moves
with time, read either as Time or as a tracker's value (a Read) that equals time.
Writes leaf-time.wire and leaf-read.wire into the directory given."""
import sys
from palladion import expr as E
from palladion.core import Camera, Light, Scene, Surface, Tracker

N = int(sys.argv[2]) if len(sys.argv) > 2 else 200


def scene(read: bool) -> Scene:
    s = Scene(fps=60)
    b = s.beat(10.0)
    s.timeline = b
    t = Tracker()
    t.value = (E.time(), 0.0)
    leaf = t.read("value") if read else E.time()
    nodes = [t, Camera(), Light(casts_shadows=False)]
    for i in range(N):
        k = float(i)
        nodes.append(Surface(lambda u, v, k=k: (u + k, v, E.sin(u * v + leaf + k)), samples=(16, 16)))
    s.add(*nodes)
    return s


for name, r in (("time", False), ("read", True)):
    scene(r).write_wire(f"{sys.argv[1]}/leaf-{name}.wire")
