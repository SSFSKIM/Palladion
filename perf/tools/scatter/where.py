"""where.py SCENE [WAY] [spp] [t]: where a way is off, as linear light by channel: by brightness, and as a picture of the ratio (grey: right; brighter: too bright)."""
import sys
from ways import *
from scipy.ndimage import uniform_filter
n = sys.argv[1]; y = sys.argv[2] if len(sys.argv) > 2 else 'all'; spp = int(sys.argv[3]) if len(sys.argv) > 3 else 1024; t = float(sys.argv[4]) if len(sys.argv) > 4 else 1.
s = Ways(n, 960, 540); b = s.BUILD_T if s.BUILD_T >= 0 else t; s.frame(b); s.build(); s.frame(b); s.rows(); s.see(t); exact(s, n, t, spp); z = np.load(f'{ROOT}/truth/{n.replace("@", "-")}-960x540-{t:.4f}.npz'); a = (z['a'] + z['b'])[:s.px]; a = a[:, :3] / np.maximum(a[:, 3:], 1); m = s.mask()
for w in y.split(','):
    s.way(w); b = s.f['sB'].to_numpy().view(np.float32).reshape(-1, 4)[:s.px, :3]; A, B = a.reshape(540, 960, 3), b.reshape(540, 960, 3); f = lambda q: uniform_filter(np.where(m[..., None], q, 0), (9, 9, 0)) / np.maximum(uniform_filter(m.astype(float), 9)[..., None], 1e-3); A, B = f(A), f(B); q = A.sum(-1); o = np.argsort(q[m]); print(n, w, 'whole ratio', (B[m].sum(0) / A[m].sum(0)).round(4)); [print('   band', i, 'light', A[m][k].mean(0).round(4), 'ratio', (B[m][k].sum(0) / A[m][k].sum(0)).round(3), 'spread', np.std(np.log(np.maximum(B[m][k], 1e-9) / np.maximum(A[m][k], 1e-9)), 0).round(3)) for i, k in enumerate(np.array_split(o, 8))]
    save(np.where(m[..., None], np.clip(.5 + 2.5 * np.log(np.maximum(B, 1e-6) / np.maximum(A, 1e-6)), 0, 1), .5), f'{n}-{w}-where.png'.replace('@', '-'))
