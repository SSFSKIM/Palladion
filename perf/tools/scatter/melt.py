"""melt.py SCENE t A B [spp]: a shape between two others: the ways inside found at time A, at B, their mean by time, and in the shape itself, each beside the exact picture."""
import sys
import ways
from ways import *
n, t, A, B = sys.argv[1], *map(float, sys.argv[2:5]); spp = int(sys.argv[5]) if len(sys.argv) > 5 else 1024; L = {}
for b in (A, B, t):
    Ways.BUILD_T = b; s = Ways(n, 960, 540); s.frame(b); s.build(); s.frame(b); s.rows(); s.see(t); s.way('fast'); L[b] = s.f['sB'].to_numpy().view(np.float32).reshape(-1, 4).copy()
a, h1, h2 = exact(s, n, t, spp); m = s.mask(); u = (t - A) / (B - A); ims = {'exact': a}; L['mean'] = L[A] * (1 - u) + L[B] * u; L['mean of logs'] = np.exp(np.log(np.maximum(L[A], 1e-9)) * (1 - u) + np.log(np.maximum(L[B], 1e-9)) * u)
for k, v in L.items(): p = ims[str(k)] = s.picture(s.buf(v, 16)); g = differ(blurred(p, 4), blurred(a, 4))[m]; print(f'{n} at {t}: ways found at {k}: over 9 px mean {g.mean():.3f} 99th {np.percentile(g, 99):.2f}', flush=True)
save(np.concatenate([np.concatenate([ims['exact'], ims[str(t)]], 1), np.concatenate([ims[str(A)], ims['mean of logs']], 1)]), f'{n}-between.png')
