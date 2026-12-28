"""The figure of the candle shot (Rain, made by PC-characters-3d): two skins that close one another, 277 moments at 24 a second from 2.5 s before the shot's first frame. And a shirt for it: two flat pieces, sewn along the shoulders, the arms and the sides."""
import os, numpy as np
from scipy.spatial import cKDTree
import mesh
HOME = os.path.expanduser('~/p3/rain/')
def back(d): return np.cumsum(np.cumsum(np.cumsum(d, 1), 0), 0) * 2e-5      # kept as differences: twice in time, once along the points; 1/50 mm


class Figure:
    def __init__(s): s.parts = [(back(d['d']), d['triangles'].astype(int)) for d in (np.load(f'{HOME}{n}.small.npz') for n in ('body', 'head'))]; s.first = -60 / 24
    def pose(s, k):
        """A part's points as a formula of time, through all moments and even in speed."""
        q = s.parts[k][0]; n = len(q)
        def f(t): u = np.clip((t - s.first) * 24, 0, n - 1 - 1e-9); i = int(u); u -= i; a, b, c, d = (q[min(max(i + j, 0), n - 1)] for j in (-1, 0, 1, 2)); v, w = (c - a) / 2, (d - b) / 2; return b + u * v + u * u * (3 * (c - b) - 2 * v - w) + u**3 * (2 * (b - c) + v + w)
        return f


def even(L, s):
    """A line of points through the corners of L, about s apart, both ends kept."""
    L = np.asarray(L, float); d = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(L, axis=0), axis=1))]); n = max(1, round(d[-1] / s)); t = np.linspace(0, d[-1], n + 1); return np.stack([np.interp(t, d, L[:, k]) for k in (0, 1)], 1)
def bow(*p, n=12):
    """A smooth line through few points."""
    from scipy.interpolate import CubicSpline
    p = np.array(p, float); d = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]); return CubicSpline(d, p)(np.linspace(0, d[-1], n * len(p)))
def shirt(fig, s, hem=.80, cuff=.47, clear=.005, rounds=400, lift=.015):
    """The shirt in the figure's first pose, arms out: pattern (points, faces), faces of the sewn cloth, its places, which pattern point each cloth point is. x to the side, z up; the warp runs up."""
    top = bow((.066, 1.318), (.14, 1.318), (.3, 1.312), (cuff, 1.293)); end = np.array([(cuff, 1.293), (cuff, 1.187)]); under = bow((cuff, 1.187), (.34, 1.165), (.25, 1.135), (.215, 1.06), (.205, .98), (.235, hem)); side = [even(x, s) for x in (top, end, under)]
    def piece(neck):          # corners run once around: from the neck's middle out, down, along the hem and back
        n = even(neck, s); h = even([(.235, hem), (0, hem - .012)], s); half = [n, *side, h]; r = np.concatenate([x[:-1] for x in half] + [half[-1][-1:]]); l = r[1:-1][::-1] * (-1, 1); rim = np.concatenate([r, l]); a = len(n) - 1; b = a + len(side[0]) - 1; c = b + len(side[1]) - 1; d = c + len(side[2]) - 1; m = len(rim); sewn = np.zeros(m, bool); sewn[a:b + 1] = sewn[c:d + 1] = True; sewn[(-np.arange(m)) % m] |= sewn; P, F = mesh.panel(rim, s); return P, F, sewn
    P1, F1, s1 = piece(bow((0, 1.205), (.035, 1.222), (.057, 1.262), (.066, 1.318))); P2, F2, s2 = piece(bow((0, 1.292), (.035, 1.297), (.066, 1.318))); a, b = np.where(s1)[0], np.where(s2)[0]; assert np.allclose(P1[a], P2[b])
    num = np.full(len(P2), -1); num[b] = a; rest = np.where(num < 0)[0]; num[rest] = len(P1) + np.arange(len(rest)); F = np.concatenate([F1, num[F2[:, [0, 2, 1]]]]); C = np.concatenate([P1, P2 + (1.2, 0)]); CF = np.concatenate([F1, F2[:, [0, 2, 1]] + len(P1)]); of = np.concatenate([np.arange(len(P1)), len(P1) + rest]); flat = np.concatenate([P1, P2[rest]]); face = np.ones(len(flat)); face[len(P1):] = -1; face[a] = 0      # 1: in front, -1: behind, 0: sewn
    # how it hangs before it falls: a pillow around her, drawn to its own lengths and kept off the skin
    V = np.concatenate([p[0][0] for p in fig.parts]); T = np.concatenate([fig.parts[0][1], fig.parts[1][1] + len(fig.parts[0][0][0])]); nv = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]]); nv = np.stack([sum(np.bincount(T[:, k], nv[:, c], len(V)) for k in range(3)) for c in range(3)], 1); nv /= np.linalg.norm(nv, axis=1, keepdims=True) + 1e-20; tree = cKDTree(V); mid = lambda x: np.interp(np.abs(x), (0, .1, .2, .5), (-.02, -.015, .010, -.004))
    d = cKDTree(flat[face == 0]).query(flat)[0]; wide = np.interp(np.abs(flat[:, 0]), (.17, .27), (.115, .055)); q = np.clip(d / wide, 0, 1); X = np.stack([flat[:, 0], mid(flat[:, 0]) - face * wide * np.sqrt(1 - (1 - q)**2), flat[:, 1] + lift], 1)
    E = mesh.edges(F)[0]; at = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); l = np.concatenate([np.linalg.norm(C[CF[:, i]] - C[CF[:, j]], axis=1) for i, j in ((0, 1), (1, 2), (2, 0))]); k = at[:, 0] * len(X) + at[:, 1]; o = np.argsort(k, kind='stable'); L = l[o[np.searchsorted(k[o], E[:, 0] * len(X) + E[:, 1])]]; many = np.bincount(E.ravel(), minlength=len(X))[:, None]
    for i in range(rounds):
        for _ in range(4): e = X[E[:, 1]] - X[E[:, 0]]; r = np.linalg.norm(e, axis=1); g = (.5 * (r - L) / r)[:, None] * e; X = X + 1.6 * np.stack([np.bincount(E[:, 0], g[:, c], len(X)) - np.bincount(E[:, 1], g[:, c], len(X)) for c in range(3)], 1) / many
        r, j = tree.query(X, workers=4); h = ((X - V[j]) * nv[j]).sum(1); X = X + nv[j] * (np.clip(clear - h, 0, .02) * (r < .06))[:, None]; m = mid(X[:, 0]); far = .004 * np.minimum(d / .01, 1); X[:, 1] = np.where(face > 0, np.minimum(X[:, 1], m - far), np.where(face < 0, np.maximum(X[:, 1], m + far), X[:, 1]))
    e = np.linalg.norm(X[E[:, 1]] - X[E[:, 0]], axis=1) / L; print(f'shirt: {len(X)} points, {len(F)} faces; before it falls its edges are {np.percentile(e, 1):.3f} to {np.percentile(e, 99):.3f} of their length, at most {e.max():.3f}; nearest to the skin {h.min() * 1e3:.1f} mm', flush=True); return C[:, ::-1].copy(), CF, F, X, of
