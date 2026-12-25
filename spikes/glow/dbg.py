import sys
from glow import *
s = scenes.SCENES[sys.argv[1]]()
w = World(s).at(float(sys.argv[2]))
L.world_open(w.w)
st=6
x = w.unshadowed_exact(st); g = x @ [.34, .46, .2]
on = g > g.max()*1e-4
def show(n, m):
    m = m[st//2::st, st//2::st]
    r = (m @ [.34, .46, .2])[on] / g[on] - 1
    print(n, "mean %+.3f rms %.3f  1%% %+.2f 99%% %+.2f" % (r.mean(), np.sqrt((r**2).mean()), *np.percentile(r, (1, 99))))
for o in (.25, .15, .1, .05):
    for c in (0, 2):
        w.cells_make(0, 3, -1)
        m, n = w.zeros(), np.zeros((w.H, w.W, 2), np.float32)
        L.cells_unshadowed(w.w, P(w.s), w.W, w.H, ctypes.byref(w.set(open=o, corners=.35, classic=c)), P(m), P(n))
        show(f"open {o} {'formula' if c else 'maps'}", m)
