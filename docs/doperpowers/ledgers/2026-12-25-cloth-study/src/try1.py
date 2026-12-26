import sys, time, numpy as np
import mesh
from sim import Run
s = float(sys.argv[1]) if len(sys.argv) > 1 else .03; P, F = mesh.lattice(3, 2, s); X = np.stack([P[:, 0], np.zeros(len(P)), P[:, 1] + 2], 1); X[:, 1] = .02 * np.sin(4 * P[:, 0])
r = Run(P, F, X, 'nylon', held=np.where(P[:, 0] < 1e-6)[0], wind=(7, 0, 0), gust=.5)
for i in range(int(sys.argv[2]) if len(sys.argv) > 2 else 30):
    t = time.time(); g = r.step(); w = time.time() - t
    if i % 3 == 2: x, v = r.read(); e = r.T.E; o = r.numbers; L = np.linalg.norm(x[o[e[:, 0]]] - x[o[e[:, 1]]], axis=1) / np.linalg.norm(r.P[e[:, 0]] - r.P[e[:, 1]], axis=1); print(i, f'card {g * 1e3:.1f} ms wall {w * 1e3:.0f}', 'box', x.min(0).round(2), x.max(0).round(2), 'speed', np.abs(v).max().round(2), 'stretch', L.min().round(3), L.max().round(3), 'found', r.lastcount[1:3], flush=True)
