"""The cheap way, for the `filter` variant: a smoothing filter (Kuwahara, four quarters) over the finished picture; it knows nothing of what is in it."""
import numpy as np
def kuwahara(a, r=5):
    a = a.astype(np.float64); H, W = a.shape[:2]; p = np.pad(a, ((r + 1, r), (r + 1, r), (0, 0)), "edge"); sat = lambda q: q.cumsum(0).cumsum(1); I, L = sat(p), p.mean(-1); I1, I2 = sat(L), sat(L * L); n = (r + 1) ** 2
    def box(S, y, x): return S[y + r + 1:y + r + 1 + H, x + r + 1:x + r + 1 + W] - S[y:y + H, x + r + 1:x + r + 1 + W] - S[y + r + 1:y + r + 1 + H, x:x + W] + S[y:y + H, x:x + W]
    I, I1, I2 = [np.pad(s, ((0, r + 2), (0, r + 2)) + (((0, 0),) if s.ndim == 3 else ()), "edge") for s in (I, I1, I2)]; best = None
    for y in (0, r):
        for x in (0, r):
            m = box(I, y, x) / n; v = box(I2, y, x) / n - (box(I1, y, x) / n) ** 2
            if best is None: best, bv = m, v
            else: k = v < bv; best = np.where(k[..., None], m, best); bv = np.where(k, v, bv)
    return best.astype(np.float32)
