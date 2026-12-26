"""Meshes for the study: patterns, tiles of 64 points with their rims, what the kernels read of them."""
import numpy as np
from scipy.spatial import Delaunay


def x2(a, b): return a[..., 0] * b[..., 1] - a[..., 1] * b[..., 0]
def lattice(w, h, s, kind='free', seed=1):
    """Points of a w x h sheet in the plane of the cloth, warp along x; faces."""
    if kind == 'grid':
        nx, ny = max(2, round(w / s)) + 1, max(2, round(h / s)) + 1; X, Y = np.meshgrid(np.linspace(0, w, nx), np.linspace(0, h, ny)); P = np.stack([X.ravel(), Y.ravel()], 1); i = (np.arange(ny - 1)[:, None] * nx + np.arange(nx - 1)).ravel(); o = (np.add.outer(np.arange(ny - 1), np.arange(nx - 1)) % 2).ravel().astype(bool)
        a, b, c, d = i, i + 1, i + nx + 1, i + nx; F = np.concatenate([np.stack([a, b, c], 1)[~o], np.stack([a, c, d], 1)[~o], np.stack([a, b, d], 1)[o], np.stack([b, c, d], 1)[o]]); return P, F
    dy = s * 3**.5 / 2; ny = max(2, round(h / dy)); nx = max(2, round(w / s)); P = []
    for j in range(ny + 1):
        x = np.linspace(0, w, nx + 1) if j % 2 == 0 else np.concatenate([[0], (np.arange(nx) + .5) * w / nx, [w]]); P.append(np.stack([x, np.full(len(x), j * h / ny)], 1))
    P = np.concatenate(P); rim = (P[:, 0] < 1e-9) | (P[:, 0] > w - 1e-9) | (P[:, 1] < 1e-9) | (P[:, 1] > h - 1e-9)
    if kind == 'free':
        r = np.random.default_rng(seed); P = P + np.where(rim[:, None], 0, r.uniform(-.38, .38, P.shape) * s)
        for _ in range(12):       # towards even triangles without a lattice's directions
            F = Delaunay(P).simplices; c = P[F].mean(1); a = np.abs(x2(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])); Q = np.zeros_like(P); W = np.zeros(len(P))
            for k in range(3): np.add.at(Q, F[:, k], c * a[:, None]); np.add.at(W, F[:, k], a)
            P = np.where(rim[:, None], P, Q / W[:, None])
    F = Delaunay(P).simplices; a = x2(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); F = np.where((a < 0)[:, None], F[:, [0, 2, 1]], F); return P, F[np.abs(a) > 1e-6 * s * s]


def within(p, rim):
    """Which of the points p lie inside the closed line rim."""
    a, b = rim, np.roll(rim, -1, 0); n = np.zeros(len(p), bool)
    for i in range(len(a)): c = (a[i, 1] > p[:, 1]) != (b[i, 1] > p[:, 1]); n ^= c & (p[:, 0] < (b[i, 0] - a[i, 0]) * (p[:, 1] - a[i, 1]) / (b[i, 1] - a[i, 1] + 1e-300) + a[i, 0])
    return n
def panel(rim, s, seed=1):
    """A flat piece of any outline: rim's points stay, first and in order; even triangles inside without a lattice's directions."""
    from scipy.spatial import cKDTree
    lo, hi = rim.min(0), rim.max(0); P = lattice(*(hi - lo), s, 'even')[0] + lo; near = cKDTree(rim); P = P + np.random.default_rng(seed).uniform(-.3, .3, P.shape) * s; P = P[within(P, rim)]; P = P[near.query(P)[0] > .62 * s]; m = len(rim); P = np.concatenate([rim, P])
    def faces(P): F = Delaunay(P).simplices; a = x2(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); F = np.where((a < 0)[:, None], F[:, [0, 2, 1]], F); F = F[np.abs(a) > 1e-3 * s * s]; return F[within(P[F].mean(1), rim)]
    for _ in range(12):
        F = faces(P); c = P[F].mean(1); a = np.abs(x2(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])); W = np.bincount(F.ravel(), np.repeat(a, 3), len(P)); Q = np.stack([np.bincount(F.ravel(), np.repeat(c[:, k] * a, 3), len(P)) for k in (0, 1)], 1); P[m:] = (Q / W[:, None])[m:]
    F = faces(P); e = set(map(tuple, edges(F)[0])); lost = [i for i in range(m) if tuple(sorted((i, (i + 1) % m))) not in e]; assert not lost, f'the outline is broken at {rim[lost][:4]}'; assert len(np.unique(F)) == len(P); return P, F


def cut(P, F, inside):
    k = inside(P[F].mean(1)); F = F[k]; u, i = np.unique(F, return_inverse=True); return P[u], i.reshape(-1, 3)


def order(P, n=64):
    """The points' new order: halves along the longer side, down to runs of n, and inside those down to 4."""
    out = []; todo = [np.arange(len(P))]
    while todo:
        i = todo.pop()
        if len(i) <= 4: out.append(i); continue
        q = P[i]; ax = np.argmax(q.max(0) - q.min(0)); m = (len(i) + n - 1) // n; k = (m // 2) * n if len(i) > n else 1 << (len(i) - 1).bit_length() - 1; j = i[np.argsort(q[:, ax], kind='stable')]; todo += [j[k:], j[:k]]
    return np.concatenate(out)


def edges(F):
    e = np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]); o = np.concatenate([F[:, 2], F[:, 0], F[:, 1]]); s = np.sort(e, 1); u, i, c = np.unique(s, axis=0, return_inverse=True, return_counts=True); i = i.reshape(-1); k = np.argsort(i, kind='stable'); first = np.concatenate([[0], np.cumsum(c)[:-1]]); two = c == 2
    return u, np.stack([u[two, 0], u[two, 1], o[k[first[two]]], o[k[first[two] + 1]]], 1)


class Tiles:
    """What every kernel reads of a mesh whose points stand in runs of 64: per tile its points (own, then rim), faces and hinges by local number, and for each own point where its forces lie."""
    def __init__(s, n, F, H=None, base=0, elastic=True):
        s.n, s.F = n, F; T = (n + 63) // 64; E, H0 = edges(F); s.E = E; H = (H0 if H is None else H) if elastic else np.zeros((0, 4), int); s.H = H; tile = lambda v: v // 64
        def by_tile(El):          # every tile with every element that touches a point of its own
            t = tile(El); a = np.repeat(np.arange(len(El)), El.shape[1]); p = np.unique(np.stack([t.ravel(), a], 1), axis=0); return p[:, 0], p[:, 1]
        tf, ef = by_tile(F); th, eh = by_tile(H) if len(H) else (np.zeros(0, int), np.zeros(0, int)); own_f = tile(F.min(1)); own_e = tile(E.min(1))
        rec, vert, tri, hin, off, gat, otri, oedge, triid, hinid = [], [], [], [], [], [], [], [], [], []; s.most = np.zeros(4, int); bf, bh = np.searchsorted(tf, np.arange(T + 1)), np.searchsorted(th, np.arange(T + 1)); of, oe = np.argsort(own_f, kind='stable'), np.argsort(own_e, kind='stable'); bof, boe = np.searchsorted(own_f[of], np.arange(T + 1)), np.searchsorted(own_e[oe], np.arange(T + 1)); near = []
        nv = nt = nh = ng = no = ne = 0; loc = np.full(n, -1)
        for t in range(T):
            a, b = t * 64, min(n, t * 64 + 64); f, h = ef[bf[t]:bf[t + 1]], eh[bh[t]:bh[t + 1]]; u = np.unique(np.concatenate([F[f].ravel(), H[h].ravel()])); rim = u[(u < a) | (u >= b)]; L = np.concatenate([np.arange(a, b), rim]); loc[L] = np.arange(len(L)); lf, lh = loc[F[f]], loc[H[h]].reshape(-1, 4); o = b - a
            at = [[] for _ in range(o)]
            if elastic:
                for k in range(3): [at[v].append(e | k << 10) for e, v in enumerate(lf[:, k]) if v < o]
                for k in range(4): [at[v].append(e | k << 10 | 1 << 12) for e, v in enumerate(lh[:, k]) if v < o]
            g = np.concatenate([[0], np.cumsum([len(x) for x in at])]); oft, oed = loc[F[of[bof[t]:bof[t + 1]]]], loc[E[oe[boe[t]:boe[t + 1]]]]
            rec.append([a + base, o, nv, len(rim), nt, len(f), nh, len(h), len(off) * 65, ng, no, len(oft), ne, len(oed), 0, 0]); vert.append(rim + base); tri.append(lf); hin.append(lh); triid.append(f); hinid.append(h); off.append(np.pad(g, (0, 65 - len(g)), mode='edge')); gat += [x for y in at for x in y]; otri.append(oft); oedge.append(oed); near.append(np.unique(tile(rim)))
            nv += len(rim); nt += len(f); nh += len(h); ng = len(gat); no += len(oft); ne += len(oed); s.most = np.maximum(s.most, [len(L), len(f), len(h), max(len(oft), len(oed))]); loc[L] = -1
        pack = lambda a: (a[:, 0] | a[:, 1] << 8 | a[:, 2] << 16 | (a[:, 3] << 24 if a.shape[1] > 3 else 0)).astype(np.uint32)
        s.rec = np.array(rec, np.uint32); s.rim = np.concatenate(vert).astype(np.uint32); s.tri, s.hin = pack(np.concatenate(tri)), pack(np.concatenate(hin)); s.off = np.concatenate(off).astype(np.uint16); s.gat = np.array(gat, np.uint16); s.otri = pack(np.concatenate(otri)); q = np.concatenate(oedge); s.oedge = (q[:, 0] | q[:, 1] << 8).astype(np.uint16); s.triid, s.hinid = np.concatenate(triid), np.concatenate(hinid)
        s.near = np.full((T, 16), 0xffffffff, np.uint32)
        for t, x in enumerate(near): s.near[t, :min(16, len(x))] = x[:16] + base // 64
        assert s.most[0] <= 256, f'a tile reads {s.most[0]} points'


class NoTiles:
    """Points that a cloth goes along with and never touches: tiles that own nothing."""
    def __init__(s, n, base): T = (n + 63) // 64; s.rec = np.zeros((T, 16), np.uint32); s.rec[:, 0] = base + 64 * np.arange(T); s.rim = s.tri = s.hin = s.otri = np.zeros(0, np.uint32); s.oedge = np.zeros(0, np.uint16); s.near = np.full((T, 16), 0xffffffff, np.uint32)


def ball(r, n=24, at=(0, 0, 0)):
    """An even ball: a subdivided icosahedron."""
    g = (1 + 5**.5) / 2; V = np.array([(-1, g, 0), (1, g, 0), (-1, -g, 0), (1, -g, 0), (0, -1, g), (0, 1, g), (0, -1, -g), (0, 1, -g), (g, 0, -1), (g, 0, 1), (-g, 0, -1), (-g, 0, 1)], float); F = np.array([(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)])
    return smooth_split(V, F, n, lambda P: P / np.linalg.norm(P, axis=1, keepdims=True) * r + np.asarray(at))
def smooth_split(V, F, n, shape):
    P, G = [], []; I = [(i, j) for i in range(n + 1) for j in range(n + 1 - i)]; ix = {x: k for k, x in enumerate(I)}; q = np.array(I) / n
    for f in F:
        a, b, c = V[f]; o = sum(map(len, P)); P.append(a + q[:, :1] * (b - a) + q[:, 1:] * (c - a)); G += [(o + ix[i, j], o + ix[i + 1, j], o + ix[i, j + 1]) for i, j in I if i + j < n] + [(o + ix[i + 1, j], o + ix[i + 1, j + 1], o + ix[i, j + 1]) for i, j in I if i + j < n - 1]
    return weld(shape(np.concatenate(P)), np.array(G))
def weld(P, F, e=1e-7):
    k, a, i = np.unique(np.round(P / e).astype(np.int64), axis=0, return_index=True, return_inverse=True); F = i.reshape(-1)[F]; F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])]; return P[a], F
def table(r, thick, s, top):
    """A round table's top with a rounded rim, even triangles of side s."""
    e = min(thick / 2, .02); prof = [(0, top)]; m = max(1, round((r - e) / s)); prof += [((r - e) * k / m, top) for k in range(1, m + 1)]; a = max(3, round(e * np.pi / 2 / s)); prof += [(r - e + e * np.sin(t), top - e + e * np.cos(t)) for t in np.linspace(0, np.pi / 2, a + 1)[1:]]; prof += [(r - e + e * np.cos(t), top - thick + e - e * np.sin(t)) for t in np.linspace(0, np.pi / 2, a + 1)[(0 if thick > 2 * e + 1e-9 else 1):]]; prof += [((r - e) * k / m, top - thick) for k in range(m - 1, -1, -1)]
    return lathe(prof, s)
def lathe(prof, s):
    P, rows = [], []
    for x, z in prof:
        n = 1 if x < 1e-9 else max(6, round(2 * np.pi * x / s)); t = np.arange(n) * 2 * np.pi / n; rows.append((sum(map(len, P)), n)); P.append(np.stack([x * np.cos(t), x * np.sin(t), np.full(n, z)], 1))
    F = []
    for (a, n), (b, m) in zip(rows, rows[1:]):
        i = j = 0
        while i < n or j < m:
            if n == 1 and j >= m or m == 1 and i >= n: break
            if m == 1 or (n > 1 and i < n and (j >= m or (i + 1) / n <= (j + 1) / m)): F.append((a + i % n, b + j % m, a + (i + 1) % n)); i += 1
            else: F.append((a + i % n, b + j % m, b + (j + 1) % m)); j += 1
    F = np.array(F); F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])]; return np.concatenate(P), F
def floor(w, s, z=0.): P, F = lattice(w, w, s, 'grid'); return np.concatenate([P - w / 2, np.full((len(P), 1), z)], 1), F
def folded(V, F, away):
    """Points of a closed body where the skin has folded into itself: `away` outside of them one is inside the body again (its winding number there, by solid angles)."""
    n = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); m = np.stack([sum(np.bincount(F[:, k], n[:, c], len(V)) for k in range(3)) for c in range(3)], 1); q = V + away * m / np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-20); out = np.zeros(len(V))
    for i in range(0, len(V), 256):
        a, b, c = (V[F[:, k]][None] - q[i:i + 256, None] for k in range(3)); la, lb, lc = (np.sqrt((x * x).sum(2)) for x in (a, b, c)); det = (a * np.cross(b, c)).sum(2); out[i:i + 256] = np.arctan2(det, la * lb * lc + (a * b).sum(2) * lc + (b * c).sum(2) * la + (c * a).sum(2) * lb).sum(1) / (2 * np.pi)
    return out > .5
