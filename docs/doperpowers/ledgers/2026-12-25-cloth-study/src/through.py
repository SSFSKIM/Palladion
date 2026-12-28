"""How many edges cross a face: of the cloth with itself, and between cloth and bodies. In 64 bits, on the processor."""
import sys, numpy as np
from scipy.spatial import cKDTree
import mesh


def crossings(V, E, W, F, same=False, block=2_000_000):
    """Pairs (edge of V, face of W) that cross; same: V is W, and pairs with a common point don't count."""
    if not len(E) or not len(F): return np.zeros((0, 2), int)
    a, b = V[E[:, 0]], V[E[:, 1]]; p, q, r = (W[F[:, k]] for k in range(3)); c, m = (p + q + r) / 3, (a + b) / 2; rf = np.sqrt(np.maximum.reduce([((x - c)**2).sum(1) for x in (p, q, r)])); re = np.linalg.norm(b - a, axis=1) / 2; out = []
    # faces by their size, so that a few large ones don't make every search wide
    lo = max(np.median(rf), 1e-9); band = np.maximum(np.ceil(np.log2(rf / lo)), 0).astype(int); T = cKDTree(m)
    for k in np.unique(band):
        ids = np.where(band == k)[0]; near = T.query_ball_point(c[ids], rf[ids].max() + re.max()); n = np.array([len(x) for x in near]); 
        if not n.sum(): continue
        f = np.repeat(ids, n); e = np.concatenate([np.asarray(x, int) for x in near if len(x)]); keep = ((m[e] - c[f])**2).sum(1) <= (rf[f] + re[e])**2; f, e = f[keep], e[keep]
        if same: keep = ~(F[f][:, :, None] == E[e][:, None, :]).any((1, 2)); f, e = f[keep], e[keep]
        for i in range(0, len(f), block):
            g, h = f[i:i + block], e[i:i + block]; d, u, v, s = b[h] - a[h], q[g] - p[g], r[g] - p[g], a[h] - p[g]; n_ = np.cross(u, v); den = (d * n_).sum(1); ok = np.abs(den) > 1e-30; den = np.where(ok, den, 1); t = -(s * n_).sum(1) / den; x = s + d * t[:, None]; nn = (n_ * n_).sum(1); y = (np.cross(x, v) * n_).sum(1) / nn; z = (np.cross(u, x) * n_).sum(1) / nn; ok &= (t > 0) & (t < 1) & (y > 0) & (z > 0) & (y + z < 1); out.append(np.stack([h[ok], g[ok]], 1))
    return np.concatenate(out) if out else np.zeros((0, 2), int)


def count(x, F, bodies):
    """cloth x cloth, cloth's edges x bodies, bodies' edges x cloth"""
    E = mesh.edges(F)[0]; r = [len(crossings(x, E, x, F, True)), 0, 0]
    for V, B in bodies:
        if len(B): r[1] += len(crossings(x, E, V, B)); r[2] += len(crossings(V, mesh.edges(B)[0], x, F))
    return r
if __name__ == '__main__':
    if sys.argv[1] == 'self':                   # what the counter itself must say
        P, F = mesh.lattice(1, 1, .1); X = np.c_[P, np.zeros(len(P))]; up = X + (0.013, .017, .01); print('two sheets 1 cm apart, 0 asked:', count(X, F, [(up, F)])[1:]); t = X.copy(); t[:, [1, 2]] = np.stack([np.full(len(P), .503), P[:, 1] - .507], 1); n = count(X, F, [(t, F)])[1:]; print('two sheets across one another, both over 5 asked:', n)
        B, G = mesh.ball(.2, 8); print('a ball by itself, 0 asked:', count(B, G, [])[0]); d = B + (.25, .003, .002); print('two balls that overlap, over 0 asked:', count(B, G, [(d, G)])[1:]); fold = np.c_[P[:, 0], P[:, 1], np.where(P[:, 0] > .5, .05, 0)]; print('a sheet with a step, 0 asked:', count(fold, F, [])[0])
        one = np.array([(0, 0, 0), (1, 0, 0), (0, 1, 0)], float); e = np.array([(.2, .2, -1), (.2, .2, 1), (.9, .9, -1), (.9, .9, 1)]); print('one edge through a face and one beside it, 1 asked:', len(crossings(e, np.array([(0, 1), (2, 3)]), one, np.array([(0, 1, 2)]))))
    else:
        from scenes import scene
        z = np.load(f'../out/{sys.argv[1]}.npz'); name, s = sys.argv[2], float(sys.argv[3]); r = scene(name, s)[3]; ts = z['t'] if 't' in z else (np.arange(len(z['x'])) + 1) / 60
        T0, T1, N = (float(a) for a in (sys.argv[4:7] if len(sys.argv) > 6 else (-1, 1e9, 9)))
        ids = np.where((ts >= T0) & (ts <= T1))[0]
        for i in ids[np.unique(np.linspace(0, len(ids) - 1, int(N)).astype(int))]: print(sys.argv[1], f't {ts[i]:.2f}: cloth in cloth {(c := count(z["x"][i].astype(float), z["F"], [(b[2](ts[i]), b[1]) for b in r.get("bodies", [])]))[0]}, cloth and bodies {c[1]} + {c[2]}', flush=True)
