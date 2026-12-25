"""disc.py SPACING FABRIC...: the laboratories' drape test, 30 cm of cloth over 18 cm (Cusick): what share of the ring's area its shadow covers when it hangs still, how many folds, and how soon it hangs still."""
import sys, numpy as np
from sim import Run, FABRIC, G9
from scenes import scene
from view import View, sheet
pics = []; C = None
for f in sys.argv[2:]:
    P, F, X, r, v = scene('disc', float(sys.argv[1]), fabric=f); R = Run(P, F, X, card=C, verbose=False, **r); C = R.c; still = None
    for i in range(240):
        R.step(); x, w = R.read(); q = (np.linalg.norm(w, axis=1)**2).mean()**.5
        if q < .004 and i > 30: still = still or R.t
        if still and R.t > still + .3: break
    rim = np.linalg.norm(P, axis=1) > .15 - .6 * float(sys.argv[1]); a = np.arctan2(x[:, 1], x[:, 0]); n = 720; b = np.floor((a + np.pi) / (2 * np.pi) * n).astype(int) % n; rad = np.zeros(n)
    E = F[:, [0, 1, 1, 2, 2, 0]].reshape(-1, 2); L = np.linspace(0, 1, 9)[:, None, None]; y = (x[E[:, 0], :2] * (1 - L) + x[E[:, 1], :2] * L).reshape(-1, 2); np.maximum.at(rad, np.floor((np.arctan2(y[:, 1], y[:, 0]) + np.pi) / (2 * np.pi) * n).astype(int) % n, np.linalg.norm(y, axis=1)); share = ((rad**2).mean() - .09**2) / (.15**2 - .09**2); s = np.convolve(np.r_[rad[-8:], rad, rad[:8]], np.ones(17) / 17, 'valid'); m = s - s.mean(); folds = int(((np.roll(m, 1) < 0) & (m >= 0)).sum()); k = FABRIC[f]; c = [(B / (k[0] * G9))**(1 / 3) * 100 for B in k[4:]]
    print(f'{f}: bending length {c[0]:.1f} and {c[1]:.1f} cm; the shadow covers {100 * share:.0f} % of the ring, {folds} folds; still after {still if still is None else round(still, 2)} s, then {q * 1e3:.1f} mm/s', flush=True); b = r['bodies'][0]; pics.append(View(C, F, P, [(b[0], b[1])], size=(480, 360), **{**v, 'eye': (.3, -.4, .55)}).frame(x, [b[0]]))
sheet('../out/disc.jpg', pics, 3)
