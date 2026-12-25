"""How far the sum over cells lies from the exact light where nothing but the body itself is in the way: alone.py scene time [crop]"""
import sys
from glow import *
s = scenes.SCENES[sys.argv[1]]()
w = World(s, crop=[float(x) for x in sys.argv[3].split(",")] if len(sys.argv) > 3 else (0, 0, 1, 1)).at(float(sys.argv[2]))
L.world_open(w.w)
x = w.exact(8192)
g = x @ [.34, .46, .2]
on = (w.s["id"] >= 0) & (g > g.max() * 1e-4)
def told_(name, m, n=None):
    r = (m @ [.34, .46, .2])[on] / g[on] - 1
    d = error(shown(m * .5), shown(x * .5), 1)[on]
    print(f"{name}: mean {r.mean():+.3f} rms {np.sqrt((r**2).mean()):.3f} 1%..99% {np.percentile(r, 1):+.2f} {np.percentile(r, 99):+.2f}; oklab {d.mean():.2f} p99 {np.percentile(d, 99):.1f}" + (f"; cells {n[on][:, 1].mean():.0f} looked {n[on][:, 0].mean():.0f}" if n is not None else ""), flush=True)
told_("again", w.exact(8192, seed=3))
told_("tree of runs", w.unshadowed(open=.25, corners=.35)[0])
def cells(finest=0, maps=2, rays=16, **k):
    w.cells_make(finest, maps, rays)
    m, n = w.zeros(), np.zeros((w.H, w.W, 2), np.float32)
    L.cells_unshadowed(w.w, P(w.s), w.W, w.H, ctypes.byref(w.set(**k)), P(m), P(n))
    told_(f"finest {finest} maps {maps} rays {rays} {k} ({w.cells_})", m, n)
for o in (.25, .15, .1):
    cells(open=o, corners=.35, maps=3)
    cells(open=o, corners=.35, maps=3, classic=2)
cells(open=.1, corners=.25, maps=2, rays=64)
# where it is off, as a picture
w.cells_make(0, 3, 32)
m, n = w.zeros(), np.zeros((w.H, w.W, 2), np.float32)
L.cells_unshadowed(w.w, P(w.s), w.W, w.H, ctypes.byref(w.set(open=.15, corners=.35)), P(m), P(n))
r = (m @ [.34, .46, .2]) / np.maximum(g, 1e-9) - 1
c = np.stack([np.clip(.5 + r * 2.5, 0, 1), np.full_like(r, .5), np.clip(.5 - r * 2.5, 0, 1)], -1) * on[..., None]
sheet([[("exact, alone", shown(x * .5)), ("cells", shown(m * .5)), ("red: +20 %, blue: -20 %", c)]], OUT / f"alone-{sys.argv[1]}.png")
