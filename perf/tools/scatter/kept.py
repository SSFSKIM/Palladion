"""Places kept on a thing, and how light goes from one to another inside it: found once, at build, from its shape at rest."""
import math, os, time
import numpy as np, numba as nb
LEVELS = 3; K3 = nb.types.UniTuple(nb.types.int64, 3)


@nb.njit(cache=True)
def darts(P, N, r, order):
    """Points of P no nearer to each other than the mean of their radii r, where they face the same way."""
    d = r.max()
    keep = np.empty(len(P), np.int64); n = 0; q = np.floor(P / d).astype(np.int64)
    head = nb.typed.Dict.empty(K3, nb.types.int64); nxt = np.full(len(P), -1, np.int64)
    for i in order:
        ok = True; a, b, e = q[i]
        for x in (-1, 0, 1):
            for y in (-1, 0, 1):
                for z in (-1, 0, 1):
                    k = (a + x, b + y, e + z)
                    if k in head:
                        j = head[k]
                        while j >= 0:
                            if (P[i, 0] - P[j, 0])**2 + (P[i, 1] - P[j, 1])**2 + (P[i, 2] - P[j, 2])**2 < .25 * (r[i] + r[j])**2 and N[i, 0] * N[j, 0] + N[i, 1] * N[j, 1] + N[i, 2] * N[j, 2] > .3: ok = False; break
                            j = nxt[j]
                    if not ok: break
                if not ok: break
            if not ok: break
        if ok: k = (a, b, e); nxt[i] = head[k] if k in head else -1; head[k] = i; keep[n] = i; n += 1
    return keep[:n]
def spread(V, F, n, seed):
    """n points on the triangles, even by area: triangle, barycentrics."""
    r = np.random.default_rng(seed); a = np.linalg.norm(np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]), axis=1) / 2; c = np.cumsum(a); t = np.minimum(np.searchsorted(c, (np.arange(n) + r.random(n)) / n * c[-1]), len(F) - 1); u, v = np.sqrt(r.random(n)), r.random(n); return t, np.stack([u * (1 - v), u * v], 1), c[-1]
def by_relief(P, N, d, small):
    """How far apart places may stand: nearer where the surface turns within that distance, further where it is flat, at about the same number in all."""
    from scipy.spatial import cKDTree
    n = len(P); m = min(n, 400000); s = np.linspace(0, n - 1, m).astype(int); T = cKDTree(P[s]); e, i = T.query(P[s], 28, workers=4); near = e < d; near[:, 0] = False; c = np.einsum('ik,ijk->ij', N[s], N[s][i]); same = near & (c > -.2); a = np.sqrt((np.where(same, np.maximum(2 - 2 * c, 0), 0)).sum(1) / np.maximum(same.sum(1), 1)); a = a[i[:, :12]].mean(1)  # the angle by which normals differ within d
    f = np.clip(.16 / np.maximum(a, 1e-3), .33, 1.35); f *= math.sqrt((1 / f**2).mean()); f = np.clip(f, max(.3, .25 * small / d), 1.6); f = f[i[:, :12]].mean(1); return d * f[T.query(P, 1, workers=4)[1]]
def on(V, F, t, b): w = np.stack([1 - b.sum(1), b[:, 0], b[:, 1]], 1); return np.einsum('ij,ijk->ik', w, V[F[t]])
def nearest(P, N, Q, M, lead=.6):
    """For each point P the place Q nearest to it that faces its way."""
    from scipy.spatial import cKDTree
    s = np.median(cKDTree(Q[:4000]).query(Q[:4000], 2)[0][:, 1]) * lead; return cKDTree(np.concatenate([Q, M * s * 2], 1)).query(np.concatenate([P, N * s * 2], 1), workers=2)[1]


class Kept:
    """places: triangle, barycentrics, rest place and normal, spots (S a place), parents; rows: entries of light exchanged."""
    def __init__(k, study, i, spacing=None, most=16384, S=8, walks=4096, M=96, relief=False):
        T = study.S.things[i]; k.i, k.S = i, S; V, F = T.V, T.F; t0 = time.time(); area = np.linalg.norm(np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]), axis=1).sum() / 2; mfp = max(T.mfp)
        k.d = d = max(spacing or .5 * mfp, math.sqrt(area / most * .68)); n = int(min(area / (d * d) * 40, 4e6)); t, b, _ = spread(V, F, n, 1); P = on(V, F, t, b); g = np.cross(V[F[t, 1]] - V[F[t, 0]], V[F[t, 2]] - V[F[t, 0]]); g /= np.maximum(np.linalg.norm(g, axis=1, keepdims=True), 1e-30); r = np.full(n, d) if not relief else by_relief(P, g, d, min(T.mfp))
        q = darts(P, g, r, np.random.default_rng(2).permutation(n)); k.n = len(q); o = morton(P[q]); q = q[o]; k.P, k.N, k.tri, k.bary, k.r = P[q], g[q], t[q], b[q], r[q]; own = nearest(P, g, k.P, k.N); k.area = np.bincount(own, minlength=k.n) * area / n; k.area = np.maximum(k.area, area / n)
        # spots: S of a place's points, the first the place itself, each as far from the others as it can be
        o = np.argsort(own, kind='stable'); st = np.searchsorted(own[o], np.arange(k.n)); cnt = np.bincount(own, minlength=k.n); k.spots = pick(P, o, st, cnt, q, S); k.st, k.sb = t[k.spots], b[k.spots]; mean_colour(study, k, T)
        # coarser levels: every 6th place or so stands for those about it
        k.level = [np.arange(k.n)]; k.nlev = [k.n]; k.up = []; Q, M_, q = k.P, k.N, k.r
        for l in range(1, LEVELS): s = darts(Q, M_, q * 2.4**l, np.random.default_rng(l).permutation(len(Q))); s = s[np.argsort(s)]; k.up.append(nearest(Q, M_, Q[s], M_[s])); Q, M_, q = Q[s], M_[s], q[s]; k.nlev.append(len(s))
        k.t_places = time.time() - t0
        key = f'{study.S.name}-{T.name}-{k.n}-{d:.5g}-{walks}-{M}-v5-{np.round(T.mfp, 7)}-{np.round(T.color, 4)}-{V.shape}-{relief}'.replace(' ', ''); import hashlib; k.path = f'{os.path.expanduser(os.environ.get("SCATTER_ROOT", "~/3d-scatter"))}/kept/{study.S.name}-{T.name}-{hashlib.md5(key.encode()).hexdigest()[:10]}.npz'
        k.walks, k.M = walks, M


def copied(k, i, R, c):
    """The places of a thing that is the shape of another, turned and moved."""
    import copy
    q = copy.copy(k); q.i, q.P, q.N, q.of = i, k.P @ R.T + c, k.N @ R.T, k; return q
def morton(P):
    q = (P - P.min(0)) / max(np.ptp(P, 0).max(), 1e-12) * 1023; q = q.astype(np.uint64)
    def s(x): x = (x | x << np.uint64(16)) & np.uint64(0x30000FF); x = (x | x << np.uint64(8)) & np.uint64(0x300F00F); x = (x | x << np.uint64(4)) & np.uint64(0x30C30C3); return (x | x << np.uint64(2)) & np.uint64(0x9249249)
    return np.argsort(s(q[:, 0]) | s(q[:, 1]) << np.uint64(1) | s(q[:, 2]) << np.uint64(2), kind='stable')
@nb.njit(cache=True)
def pick(P, order, st, cnt, first, S):
    out = np.empty((len(first), S), np.int64)
    for i in range(len(first)):
        out[i, 0] = first[i]; m = cnt[i]
        for k in range(1, S):
            best, at = -1., first[i]
            for a in range(m):
                p = order[st[i] + a]; d = 1e30
                for j in range(k): o = out[i, j]; d = min(d, (P[p, 0] - P[o, 0])**2 + (P[p, 1] - P[o, 1])**2 + (P[p, 2] - P[o, 2])**2 + (0. if j else 0.))
                if d > best: best, at = d, p
            out[i, k] = at
    # the farthest points lie on the rim: draw them in, so that they stand for equal areas
    return out
def mean_colour(study, k, T):
    if T.tex is None: k.colour = np.tile(np.asarray(T.color, np.float32), (k.n, 1)); return
    a = study.S.tex[T.tex].astype(np.float32) / 255; a = np.where(a <= .04045, a / 12.92, ((a + .055) / 1.055)**2.4); uv = on3(T.uv, T.F, k.st.ravel(), k.sb.reshape(-1, 2)); h, w = a.shape[:2]; c = a[np.floor((1 - uv[:, 1]) % 1 * h).astype(int) % h, np.floor(uv[:, 0] % 1 * w).astype(int) % w]; k.colour = c.reshape(k.n, k.S, 3).mean(1)
def on3(A, F, t, b): w = np.stack([1 - b.sum(1), b[:, 0], b[:, 1]], 1); return np.einsum('ij,ijk->ik', w, A[F[t]])


@nb.njit(parallel=True, cache=True)
def thin(rows, up0, up1, n1, n2, M):
    """Dense rows (places, places, 3) to M entries each: by single place, by group, by group of groups. What weighs least is told by the coarsest."""
    R, n0 = rows.shape[0], rows.shape[1]; idx = np.full((R, M), -1, np.int64); w = np.zeros((R, M, 3), np.float32)
    for r in nb.prange(R):
        g1 = np.zeros((n1, 3), np.float32); g2 = np.zeros((n2, 3), np.float32); m1 = np.zeros(n1, np.float32)
        for j in range(n0):
            if rows[r, j, 0] + rows[r, j, 1] + rows[r, j, 2] > 0:
                for c in range(3): g1[up0[j], c] += rows[r, j, c]
        for j in range(n1):
            for c in range(3): g2[up1[j], c] += g1[j, c]
        # how much is lost if a group is told as one: its weight. Split the heaviest until the row is full.
        s2 = g2[:, 0] + g2[:, 1] + g2[:, 2]; s1 = g1[:, 0] + g1[:, 1] + g1[:, 2]; k2 = 0; a2 = np.argsort(-s2); full = s2.sum(); held = 0.; most2 = M * 45 // 100
        for j in a2:  # what is least of the far light is left out, and the row made up for it below
            if s2[j] <= 0: break
            if k2 >= most2 and s2[j] < .02 * full or k2 >= M - 8: s2[a2[k2:]] = 0; break
            k2 += 1; held += s2[j]
        for j in range(n1):
            if s2[up1[j]] <= 0: s1[j] = 0; g1[j] = 0
        k1 = np.bincount(up1, minlength=n2); c1 = np.zeros(n2, np.int64); c0 = np.zeros(n1, np.int64)
        for j in range(n1): c1[up1[j]] += s1[j] > 0
        for j in range(n0): c0[up0[j]] += rows[r, j, 0] + rows[r, j, 1] + rows[r, j, 2] > 0
        o2 = np.zeros(n2, np.bool_); o1 = np.zeros(n1, np.bool_); total = k2; a1 = np.argsort(-s1); i2 = i1 = 0
        while True:  # open whichever group holds more light for each entry it costs
            while i1 < n1 and s1[a1[i1]] > 0 and not o2[up1[a1[i1]]] and i2 >= n2: i1 += 1
            v2 = s2[a2[i2]] * .35 if i2 < n2 else 0.; v1 = s1[a1[i1]] if i1 < n1 else 0.
            if v2 <= 0 and v1 <= 0: break
            if v1 > 0 and v1 >= v2 or v2 <= 0:
                j = a1[i1]; i1 += 1
                if not o2[up1[j]]:
                    p = up1[j]
                    if total + c1[p] - 1 > M: continue
                    o2[p] = True; total += c1[p] - 1
                if total + c0[j] - 1 > M: continue
                o1[j] = True; total += c0[j] - 1
            else:
                j = a2[i2]; i2 += 1
                if o2[j]: continue
                if total + c1[j] - 1 > M: continue
                o2[j] = True; total += c1[j] - 1
        k = 0
        for j in range(n2):
            if s2[j] > 0 and not o2[j] and k < M: idx[r, k] = n0 + n1 + j; w[r, k] = g2[j]; k += 1
        for j in range(n1):
            if s1[j] > 0 and o2[up1[j]] and not o1[j] and k < M: idx[r, k] = n0 + j; w[r, k] = g1[j]; k += 1
        for j in range(n0):
            if rows[r, j, 0] + rows[r, j, 1] + rows[r, j, 2] > 0 and o1[up0[j]] and k < M: idx[r, k] = j; w[r, k] = rows[r, j]; k += 1
        for c in range(3):
            a = rows[r, :, c].sum(); b = w[r, :k, c].sum()
            if b > 0: w[r, :k, c] *= a / b
    return idx, w
@nb.njit(parallel=True, cache=True)
def by_formula(P, N, A, colour, mfp, b, n):
    """Rows without a walk: Christensen and Burley's profile by the straight distance through the thing, as if it had no other side. For what has no time for walks."""
    out = np.zeros((n, len(P), 3), np.float32)
    for r in nb.prange(n):
        i = b + r
        for c in range(3):
            C = min(colour[i, c], .999); k = (1.9 - C + 3.5 * (C - .8)**2) / mfp[c]; r0 = math.sqrt(A[i] / math.pi); out[r, i, c] = C * (1 - .25 * math.exp(-k * r0) - .75 * math.exp(-k * r0 / 3))
            for j in range(len(P)):
                if j != i:
                    d = math.sqrt((P[i, 0] - P[j, 0])**2 + (P[i, 1] - P[j, 1])**2 + (P[i, 2] - P[j, 2])**2)
                    if k * d < 30: out[r, j, c] = C * k * (math.exp(-k * d) + math.exp(-k * d / 3)) / (8 * math.pi * d) * A[j]
    return out
def gather_groups(r, b, k, G1, G2, C):
    """Adds the rows of places b.. to those of their groups, told by groups: what is far away is taken from there, where many more walks stand behind it."""
    from scipy.sparse import csr_matrix
    n = len(r); c1 = np.stack([csr_matrix((np.ones(k.n), (np.arange(k.n), k.up[0])), shape=(k.n, k.nlev[1])).T.dot(r[..., c].T).T for c in range(3)], 2); c2 = np.stack([csr_matrix((np.ones(k.nlev[1]), (np.arange(k.nlev[1]), k.up[1])), shape=(k.nlev[1], k.nlev[2])).T.dot(c1[..., c].T).T for c in range(3)], 2); g = k.up[0][b:b + n]; np.add.at(G1, g, c1); np.add.at(G2, k.up[1][g], c2)
def centres(k):
    c = [k.P]; q = [k.N]; a = [k.area]
    for l in range(1, LEVELS): up = k.up[l - 1]; n = k.nlev[l]; w = np.bincount(up, weights=a[-1], minlength=n); c.append(np.stack([np.bincount(up, weights=a[-1] * c[-1][:, i], minlength=n) for i in range(3)], 1) / w[:, None]); m = np.stack([np.bincount(up, weights=a[-1] * q[-1][:, i], minlength=n) for i in range(3)], 1); q.append(m / np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9)); a.append(w)
    return c, q, a
def smooth_far(k, x, w, G1, G2, walks, tau=4.):
    """What a place takes from far away changes slowly from place to place: it comes from the rows of the groups about it, between them by distance."""
    from scipy.spatial import cKDTree
    c, q, a = centres(k); n1 = k.nlev[1]; G1 = G1 / np.bincount(k.up[0], minlength=n1)[:, None, None]; G2 = G2 / np.bincount(k.up[1][k.up[0]], minlength=k.nlev[2])[:, None, None]; D1, D2 = k.r * 2.4, k.r * 2.4**2; m1, m2 = k.d * 2.4, k.d * 2.4**2; out = w.copy(); far = np.zeros(x.shape, bool)
    def about(l, D): d, i = cKDTree(np.concatenate([c[l], q[l] * D], 1)).query(np.concatenate([k.P, k.N * D], 1), min(6, k.nlev[l])); s = np.maximum(1 - (d / (d[:, -1:] * 1.001 + 1e-12))**2, 0)**2 + 1e-9; return i, s / s.sum(1, keepdims=True)
    i1, s1 = about(1, m1); i2, s2 = about(2, m2); ok = x >= 0; lev = np.where(x >= k.n + n1, 2, np.where(x >= k.n, 1, 0)); g = np.where(lev == 2, x - k.n - n1, np.where(lev == 1, x - k.n, x)); r = np.arange(k.n)[:, None]
    for l in (0, 1, 2):
        m = ok & (lev == l); i, j = np.nonzero(m); e = g[i, j]; d = np.linalg.norm(c[l][e] - k.P[i], axis=1); f2 = d > tau * D2[i]; f1 = ~f2 & (d > tau * D1[i]) if l < 2 else np.zeros(len(d), bool)
        for f, G, near, sh in ((f1, G1, i1, s1), (f2, G2, i2, s2)):
            if not f.any(): continue
            ii, jj, ee = i[f], j[f], e[f]
            if G is G1: p, part = (ee, 1.) if l == 1 else (k.up[0][ee], a[0][ee] / a[1][k.up[0][ee]])
            else: p1 = ee if l == 1 else k.up[0][ee] if l == 0 else None; p, part = (ee, 1.) if l == 2 else (k.up[1][p1], a[l][ee] / a[2][k.up[1][p1]])
            v = sum(G[near[ii, h], p] * sh[ii, h][:, None] for h in range(near.shape[1])); out[ii, jj] = v * (np.asarray(part).reshape(-1, 1) if np.ndim(part) else part); far[ii, jj] = True
    # the groups say how far light is shared out, the place's own walks how much of it there is
    a, b = (w * far[..., None]).sum(1), (out * far[..., None]).sum(1); e = 40. / walks; out *= np.where(far[..., None], ((a + e) / (b + e))[:, None], 1); return out
def grid(P, rho, side):
    """For each cell of side `side`, by hash, the places whose reach `rho` touches it: a reader asks one cell."""
    m = 1 << max(10, int(math.ceil(math.log2(len(P) * 8)))); lo = np.floor((P - rho[:, None]) / side).astype(np.int64); hi = np.floor((P + rho[:, None]) / side).astype(np.int64); H, J = [], []; w = (hi - lo).max(0) + 1
    for x in range(w[0]):
        for y in range(w[1]):
            for z in range(w[2]): c = lo + (x, y, z); near = np.clip(P, c * side, (c + 1) * side); j = np.flatnonzero((c <= hi).all(1) & (((near - P)**2).sum(1) < rho**2)); q = c[j].astype(np.uint32); H.append(((q[:, 0] * np.uint32(73856093)) ^ (q[:, 1] * np.uint32(19349663)) ^ (q[:, 2] * np.uint32(83492791))) & np.uint32(m - 1)); J.append(j)
    H, J = np.concatenate(H), np.concatenate(J); o = np.argsort(H, kind='stable'); c = np.bincount(H, minlength=m); return np.stack([np.r_[0, np.cumsum(c)[:-1]], c], 1).astype(np.uint32), J[o], m
