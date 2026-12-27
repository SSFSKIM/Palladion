"""beside.py scene spacing steps OUT [key=value ...]: the study's own run of a scene without bodies, and the same cloth for the engine's pld_sim_cloth: OUT.in; its places by step: OUT.npy. beside.py compare OUT: how far the two lie apart, step by step."""
import sys, numpy as np
if sys.argv[1] == 'compare':
    a = np.load(sys.argv[2] + '.npy'); b = np.fromfile(sys.argv[2] + '.out', np.float32).reshape(-1, a.shape[1], 3); d = np.linalg.norm(a - b[:len(a)], axis=2)
    for k in [0, 1, 2, 3, 5, 10, 20, 40, 60, 120, 240]:
        if k < len(d): print(f'step {k}: median {np.median(d[k]):.2e}, most {d[k].max():.2e} m; went {np.linalg.norm(a[k] - a[0], axis=1).max():.3f}')
    sys.exit()
from sim import Run, layers, FABRIC
from scenes import scene
name, s, n, out = sys.argv[1], float(sys.argv[2]), int(sys.argv[3]), sys.argv[4]; o = {k: eval(v) for k, v in (a.split('=') for a in sys.argv[5:])}; P, F, X, r, v = scene(name, s, **o); r.setdefault('soft', .25); R = Run(P, F, X, **r)
q = R.numbers; at = np.asarray(X)[q]; lay = np.stack(layers(R.P, R.F, r.get('hem')), 1) if r.get('hem') else None; inv = np.empty(len(q), int); inv[q] = np.arange(len(q)); held = inv[r['held']]; f = FABRIC[r['fabric']]
with open(out + '.in', 'wb') as w:
    w.write(np.array([R.n, len(R.F), len(held), lay is not None, n], np.uint32).tobytes()); w.write(np.array([1 / R.fps, f[0], f[1], f[2], f[3], f[4], f[5], .35, r.get('loss', .001), *r.get('wind', (0, 0, 0)), r.get('gust', 0), r.get('gust_size', 1.5)], np.float64).tobytes())
    w.write(R.F.astype(np.uint32).tobytes()); w.write(R.P[R.F].astype(np.float64).tobytes()); w.write(at.astype(np.float32).tobytes())
    if lay is not None: w.write(lay.astype(np.float32).tobytes())
    w.write(held.astype(np.uint32).tobytes())
xs = [at.astype(np.float32)]; t = 0
for k in range(n): t += R.step(); xs.append(R.read()[0][q])
print(f'{n} steps: {t:.2f} s'); np.save(out + '.npy', np.array(xs, np.float32))
