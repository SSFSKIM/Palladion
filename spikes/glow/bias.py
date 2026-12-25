"""Where an even error comes from: the sum over cells beside the exact light, step by step, on the parts of a picture that lie far and near."""
import sys
from glow import *
s = scenes.SCENES[sys.argv[1]]()
w = World(s).at(float(sys.argv[2]))
st = 5
S = lambda m: m[st // 2::st, st // 2::st]
L.world_open(w.w)
free = w.unshadowed_exact(st) @ [.34, .46, .2]
alone = S(w.exact(16384)) @ [.34, .46, .2]
def tell(name, x, rays, maps=2, **k):
    w.cells_make(0, maps, rays)
    m, n = w.zeros(), np.zeros((w.H, w.W, 2), np.float32)
    L.cells_unshadowed(w.w, P(w.s), w.W, w.H, ctypes.byref(w.set(**{**dict(corners=.35), **k})), P(m), P(n))
    on = x > x.max() * 1e-3
    r = (S(m) @ [.34, .46, .2])[on] / x[on] - 1
    near = x[on] > x.max() * .1
    print(f"{name:34s} {k}: far {r[~near].mean():+.3f} rms {np.sqrt((r[~near] ** 2).mean()):.3f}; near {r[near].mean():+.3f} rms {np.sqrt((r[near] ** 2).mean()):.3f}")
for o, f in ((.2, 1), (.2, 5), (.2, 10), (.1, 1), (.1, 5), (.1, 10)):
    L.flat(f)
    print(f, end=' ')
    for c in (0,):
        tell(("middle of the cell" if c else "middle leant") + ", nothing hides", free, -1, open=o, classic=c)
        tell(("middle of the cell" if c else "middle leant") + ", it hides itself", alone, int(sys.argv[3]), open=o, classic=c)
