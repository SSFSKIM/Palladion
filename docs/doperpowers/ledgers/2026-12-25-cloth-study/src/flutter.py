"""flutter.py RUN.npz ..: how a flag of look.py (clip=True) beats: its free edge's middle, across the wind, from 1 s on; and how crumpled it is, the angle between neighbouring faces by how far apart they lie."""
import sys, numpy as np
for f in sys.argv[1:]:
    z = np.load(f); x, F, P, t = z['x'].astype(float), z['F'], z['P'], z['t']; k = t > 1; x, t = x[k], t[k]; L = P[:, 0].max(); H = P[:, 1].max(); edge = np.where(P[:, 0] > L - 1e-3)[0]; e = edge[np.argsort(P[edge, 1])]; y = x[:, e, 1]
    d = y - y.mean(0); w = np.hanning(len(t))[:, None]; S = (np.abs(np.fft.rfft(d * w, axis=0))**2).sum(1); fr = np.fft.rfftfreq(len(t), t[1] - t[0]); S[0] = 0
    n = np.cross(x[:, F[:, 1]] - x[:, F[:, 0]], x[:, F[:, 2]] - x[:, F[:, 0]]); n /= np.linalg.norm(n, axis=2, keepdims=True); c = P[F].mean(1); g = np.random.default_rng(1); a = g.integers(0, len(F), 200000); a = a[c[a, 0] > L / 3]; out = []
    for r in (.05, .1, .2, .4, .8):
        th = g.uniform(0, 2 * np.pi, len(a)); q = c[a] + r * np.stack([np.cos(th), np.sin(th)], 1); ok = (q > 0).all(1) & (q[:, 0] < L) & (q[:, 1] < H); from scipy.spatial import cKDTree; b = cKDTree(c).query(q[ok])[1]; out.append(np.degrees(np.sqrt((np.arccos(np.clip((n[::5, a[ok]] * n[::5, b]).sum(2), -1, 1))**2).mean())))
    print(f"{f.split('/')[-1]:12} free edge across the wind: rms {y.std(0).mean() * 100:.0f} cm, middle to {np.ptp(y[:, len(e) // 2]) * 100:.0f} cm, mostly {(S * fr).sum() / S.sum():.1f} beats a second (strongest {fr[S.argmax()]:.1f}); turns by " + ', '.join(f'{o:.0f}° over {r * 100:.0f} cm' for o, r in zip(out, (.05, .1, .2, .4, .8))))
