"""from_saved.py RUN SCENE SPACING T0 FRAMES: goes on from a saved run's places at T0 (speeds by difference) and counts what crosses at every frame."""
import sys, time, numpy as np
from sim import Run
from scenes import scene
from through import count
z = np.load(f'../out/{sys.argv[1]}.npz'); P, F, X, r, v = scene(sys.argv[2], float(sys.argv[3])); t = z['t']; i = int(np.argmin(np.abs(t - float(sys.argv[4])))); x = z['x']; R = Run(P, F, X, t0=float(t[i]), **r); o = R.numbers
full = R.b['X'].get(); full[:R.n] = x[i][o]; R.b['X'].put(full); S = np.zeros((R.N, 6), np.float32); S[:R.n, 3:] = ((x[i + 1] - x[i - 1]) / (t[i + 1] - t[i - 1]))[o]; R.b['S0'].put(S); s = lambda: count(R.read()[0].astype(float), F, [(b[2](R.t), b[1]) for b in r['bodies']])
print(f'start t {R.t:.3f}', s(), flush=True)
for k in range(int(sys.argv[5])): a = time.time(); R.step(); print(f't {R.t:.3f} crossings {s()} hits {R.lastcount[2]} left out {[len(q) for q in R.left_out()]} clock {time.time() - a:.0f} s', flush=True)
