"""rest.py SCENE SPACING SECONDS key=value...: what still moves when a cloth has come to rest: each half second the mean speed as the solver has it, the way from frame to frame, and whether it is the part that lies on something."""
import sys, numpy as np
from sim import Run
from scenes import scene
o = {k: eval(v) for k, v in (a.split('=') for a in sys.argv[4:])}; P, F, X, r, v = scene(sys.argv[1], float(sys.argv[2]), **o); R = Run(P, F, X, **r); rms = lambda a: (a**2).sum(-1).mean()**.5 * 1e3; prev = None; hist = []
for i in range(round(float(sys.argv[3]) * 60)):
    R.step(); x, w = R.read(); hist.append(x.astype(float)); hist = hist[-31:]
    if (i + 1) % 30 == 0:
        h = np.array(hist); d = np.diff(h, axis=0) * 60; q = np.empty((R.n, 3)); q[R.numbers] = R.b['S1' if R.flip else 'S0'].get(R.n)[:, 3:]; m = np.zeros(R.n); m[R.numbers] = R.b['many'].get(R.n); on = m > 0; drift = np.linalg.norm(h[-1] - h[0], axis=1); shake = np.linalg.norm(h - h.mean(0), axis=2).max(0); print(f't {R.t:.1f}: mm/s momentary {rms(q):.1f}, last ms {rms(w):.1f} (lying {rms(w[on]) if on.any() else 0:.1f}, hanging {rms(w[~on]):.1f}), frame to frame {rms(d[-1]):.2f} at most {np.linalg.norm(d[-1], axis=1).max() * 1e3:.1f}; in half a second a point went {np.percentile(drift, 50) * 1e3:.3f} mm at half, {drift.max() * 1e3:.2f} at most; {on.sum()} of {R.n} touch', flush=True)
