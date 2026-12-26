"""still.py SCENE SPACING SECONDS [key=value ..]: from when on a cloth that came to rest can be given as one and the same sample, and how fast its points still go."""
import sys, time, numpy as np
from sim import Run
from scenes import scene
o = {k: eval(v) for k, v in (a.split('=') for a in sys.argv[4:])}; P, F, X, r, v = scene(sys.argv[1], float(sys.argv[2]), **o); R = Run(P, F, X, **r); old = None; kept = None; same = 0; t0 = time.time()
for i in range(round(float(sys.argv[3]) * R.fps)):
    R.step(); y = R.read()[0]
    if kept is None or np.abs(y - kept).max() > 2e-5: kept = y; same = 0
    else: same += 1
    if i % 30 == 29: s = R.b['S1' if R.flip else 'S0'].get(R.n)[:, :3].astype(float) + R.b['X'].get(R.n); w = R.read()[1]; w = np.linalg.norm(w, axis=1); print(f't {R.t:.1f}: the last {same} samples are one within .02 mm, fastest {w.max() * 1e3:.3f} mm/s, middling {np.median(w) * 1e3:.4f}, periods {R.per} ({time.time() - t0:.0f} s)', flush=True); old = s
