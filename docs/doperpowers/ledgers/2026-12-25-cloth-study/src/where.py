"""where.py RUN SCENE SPACING first|fast: the first crossing of cloth with itself and what lies there; or where the fastest points are."""
import sys, numpy as np, mesh
from through import crossings
from scenes import scene
z = np.load(f'../out/{sys.argv[1]}.npz'); x, F, t = z['x'], z['F'], z['t']; E = mesh.edges(F)[0]; r = scene(sys.argv[2], float(sys.argv[3]))[3]
if sys.argv[4] == 'first':
    f = lambda i: crossings(x[i].astype(float), E, x[i].astype(float), F, True); lo, hi = int(np.searchsorted(t, 1.75)), int(np.searchsorted(t, 2.62))
    while hi - lo > 1: m = (lo + hi) // 2; lo, hi = (lo, m) if len(f(m)) else (m, hi)
    for i in (hi - 1, hi, hi + 1, hi + 10): print(f'frame {i} t {t[i]:.3f}: {len(f(i))} crossings')
    c = f(hi); P = z['P']; pat = P[r['pattern_of']] if 'pattern_of' in r else P; o = mesh.order(pat); inv = np.empty(len(o), int); inv[o] = np.arange(len(o)); L = lambda i, e: np.linalg.norm(x[i][e[0]] - x[i][e[1]])
    for e, g in c: a, b = E[e], F[g]; X = x[hi - 1]; q = X[b]; n = np.cross(q[1] - q[0], q[2] - q[0]); n /= np.linalg.norm(n); print('edge', a, 'pieces', inv[a] // 64, 'face', b, 'pieces', inv[b] // 64, 'in the pattern', np.linalg.norm(pat[a].mean(0) - pat[b].mean(0)).round(4), 'm apart; at', x[hi][a].mean(0).round(3), 'speed m/s', (np.linalg.norm(x[hi][a] - x[hi - 1][a], axis=1) * 60).round(2), 'a frame before: heights over the face, mm', ((X[a] - q[0]) @ n * 1e3).round(2), 'edge', (L(hi, a) * 1e3).round(2), 'mm')
    from scipy.spatial import cKDTree; b = r['bodies'][-1]; d = cKDTree(b[2](t[hi])).query(x[hi][E[c[:, 0]]].reshape(-1, 3))[0]; print('from the arm\'s points, mm', (d * 1e3).round(1))
else:
    v = np.linalg.norm(np.diff(x, axis=0), axis=2) * 60; a = np.linalg.norm(x[2:] - 2 * x[1:-1] + x[:-2], axis=2) * 3600; rim = np.zeros(x.shape[1], bool); s, n = np.unique(np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1), axis=0, return_counts=True); rim[s[n == 1].ravel()] = True
    for i in np.linspace(len(v) // 3, len(v) - 2, 6).astype(int): k = np.argsort(-v[i])[:5]; print(f't {t[i]:.2f} frame to frame m/s: median {np.median(v[i]):.3f} 99.9 % {np.percentile(v[i], 99.9):.2f} most {v[i].max():.2f}; turn of speed m/s2: median {np.median(a[i]):.1f} 99.9 % {np.percentile(a[i], 99.9):.0f}; fastest at', x[i][k].round(2).tolist()[:3], 'on the rim', rim[k].tolist())
