"""Writes what the card's kernels need for a scene at a moment, and the processor's own answer beside it: card_data.py scene time"""
import sys
from glow import *
s = scenes.SCENES[sys.argv[1]]()
t = float(sys.argv[2])
w = World(s, 1920, 1080).at(t)
k = dict(open=.15, corners=.35, reach=.2, widest=24, sharp=.6)
m = w.places(finest=0, maps=2, maprays=16, **k)
c = w.cells_
n = c["cells"]
cell, sends, hidden, points, count, box = np.zeros((n, 32), np.float32), np.zeros((c["maps"], 64, 3), np.float32), np.zeros((c["maps"], 64, 3), np.float32), np.zeros((c["own"], 64, 8, 3), np.float32), np.zeros((c["own"], 64), np.uint8), np.zeros((n, 6), np.float32)
L.cells_write(P(cell), P(sends), P(hidden), P(points), P(count))
L.cells_boxes(P(box))
b = int(L.body_info(w.w, P(np.zeros(3))))
tri, light = np.zeros((b, 9), np.float32), np.zeros((b, 3), np.float32)
L.body_write(w.w, P(tri), P(light))
um, _ = w.zeros(), None
L.cells_unshadowed(w.w, P(w.s), w.W, w.H, ctypes.byref(w.set(**k)), P(um), P(np.zeros((w.H, w.W, 2), np.float32)))
v, _, ix, _ = w.rest_
np.savez(OUT / f"card-{s.name}.npz", cell=cell, box=box, sends=sends, hidden=hidden, points=points, count=count, tri=tri, light=light, at=w.s["at"], g=w.s["g"], n=w.s["n"], id=w.s["id"], rest_v=v, rest_t=ix, whole=um, lit=m, share=w.share)
print(s.name, t, c, b, w.stats)
