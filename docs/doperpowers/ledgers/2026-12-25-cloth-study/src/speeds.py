"""speeds.py SCENE SPACING SECONDS key=value...: which speed should a sample carry? A run read 240 times a second, one read in four kept as a sample; how far the way between samples is from what the cloth did, by the speed that goes with each sample."""
import sys, numpy as np
from sim import Run
from scenes import scene
o = {k: eval(v) for k, v in (a.split('=') for a in sys.argv[4:])}; P, F, X, r, v = scene(sys.argv[1], float(sys.argv[2]), **o); R = Run(P, F, X, fps=240, **r); x, m, w = [], [], []
for i in range(round(float(sys.argv[3]) * 240) // 4 * 4 + 1): R.step(); a, b = R.read(); x.append(a.astype(float)); w.append(b); q = np.empty_like(b); q[R.numbers] = R.b['S1' if R.flip else 'S0'].get(R.n)[:, 3:]; m.append(q)
x, m, w = np.array(x), np.array(m), np.array(w); h = 4 / 240; k = np.arange(0, len(x), 4); d = np.gradient(x[k], h, axis=0)
def way(V):
    e = []
    for u in (.25, .5, .75): p, q = x[k[:-1]], x[k[1:]]; y = p + (q - p) * (3 * u * u - 2 * u**3) + h * (V[:-1] * (u**3 - 2 * u * u + u) + V[1:] * (u**3 - u * u)); e.append(np.linalg.norm(y - x[k[:-1] + round(4 * u)], axis=2))
    return np.array(e)[:, 1:-1] * 1e3
print(f'{sys.argv[1]} {R.n} points: fastest momentary {np.linalg.norm(m, axis=2).max():.1f} m/s, mean of the last ms {np.linalg.norm(w, axis=2).max():.1f}, from sample to sample {np.linalg.norm(d, axis=2).max():.1f}')
for n, V in (('no speed, straight on', None), ('momentary', m[k]), ('mean of the last ms', w[k]), ('from the samples beside it', d)):
    e = way(V) if V is not None else np.array([np.linalg.norm(x[k[:-1]] * (1 - u) + x[k[1:]] * u - x[k[:-1] + round(4 * u)], axis=2) for u in (.25, .5, .75)])[:, 1:-1] * 1e3; print(f'  {n}: off by {np.percentile(e, 50):.3f} mm at half, {np.percentile(e, 99):.2f} at 99 of 100, {e.max():.2f} at most', flush=True)
