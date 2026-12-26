"""Places kept on a thing, and how light goes from one to another inside it: found once, at build, from its shape at rest."""
import math, os, time
import numpy as np, numba as nb
LEVELS = 5; K3 = nb.types.UniTuple(nb.types.int64, 3)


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
def by_view(S, i, F, t, b, mfp, H=1080, frames=13):
    """How much further apart places may stand for what the film's cameras see of them: 1 where a pixel is under a tenth of the medium's way, up to 3 where it is wider; 0 for what no camera ever has in its frame."""
    T = S.things[i]; best = np.full(len(t), 1e30)
    for u in np.linspace(0, S.dur, frames):
        e, rx, ry, rz, fov = S.camera(u); k = math.tan(fov / 2); p0 = T.at(u) if T.at is not None else T.V
        for c in [i] + [j for j, q in enumerate(S.things) if q.same == i]: q = p0 if c == i else p0 @ S.things[c].pose[0].T + S.things[c].pose[1]; d = on(q, F, t, b) - e; z = np.maximum(-d @ rz, 0); ok = (-d @ rz > -3 * mfp) & (np.abs(d @ rx) < 1.03 * z * k * 16 / 9 + 3 * mfp) & (np.abs(d @ ry) < 1.03 * z * k + 3 * mfp); best = np.where(ok, np.minimum(best, z * 2 * k / H), best)
    return np.where(best < 1e29, np.clip(best / (.1 * mfp), 1, 3), 0)
def on(V, F, t, b): w = np.stack([1 - b.sum(1), b[:, 0], b[:, 1]], 1); return np.einsum('ij,ijk->ik', w, V[F[t]])
def nearest(P, N, Q, M, lead=.6):
    """For each point P the place Q nearest to it that faces its way."""
    from scipy.spatial import cKDTree
    s = np.median(cKDTree(Q[:4000]).query(Q[:4000], 2)[0][:, 1]) * lead; return cKDTree(np.concatenate([Q, M * s * 2], 1)).query(np.concatenate([P, N * s * 2], 1), workers=2)[1]


class Kept:
    """places: triangle, barycentrics, rest place and normal, spots (S a place), parents; rows: entries of light exchanged."""
    def __init__(k, study, i, spacing=None, most=16384, S=8, walks=4096, M=96, relief=False, seen=True):
        T = study.S.things[i]; k.i, k.S = i, S; V, F = T.V, T.F; t0 = time.time(); area = np.linalg.norm(np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]), axis=1).sum() / 2; mfp = float(np.median(T.mfp))
        room = area * .68; w_ = None
        if seen: t, b, _ = spread(V, F, 200000, 1); f = by_view(study.S, i, F, t, b, mfp); w_ = np.where(f > 0, f, 6.); room = room * (1 / w_**2).mean()
        k.d = d = max(spacing or .5 * mfp, math.sqrt(room / most)); n = int(min(area / (d * d) * 40, 60 * most)); t, b, _ = spread(V, F, n, 1); P = on(V, F, t, b); g = np.cross(V[F[t, 1]] - V[F[t, 0]], V[F[t, 2]] - V[F[t, 0]]); g /= np.maximum(np.linalg.norm(g, axis=1, keepdims=True), 1e-30); r = np.full(n, d) if not relief else by_relief(P, g, d, min(T.mfp)); k.seen = np.ones(n, bool)
        if seen: f = by_view(study.S, i, F, t, b, mfp); k.seen = f > 0; r = np.where(k.seen, r * np.maximum(f, 1), 6 * d); r *= max(1., math.sqrt((1 / r**2).mean() * room / (1 / w_**2).mean() / most))
        o = np.random.default_rng(2).permutation(n); q = np.concatenate([(lambda j: j[darts(P[j], g[j], r[j], np.arange(len(j)))])(o[k.seen[o] == z]) if (k.seen == z).any() else np.zeros(0, int) for z in (True, False)]); k.n = len(q); o = morton(P[q]); q = q[o]; k.P, k.N, k.tri, k.bary, k.r, k.seen = P[q], g[q], t[q], b[q], r[q], k.seen[q]; own = nearest(P, g, k.P, k.N); k.area = np.bincount(own, minlength=k.n) * area / n; k.area = np.maximum(k.area, area / n)
        # spots: S of a place's points, the first the place itself, each as far from the others as it can be
        o = np.argsort(own, kind='stable'); st = np.searchsorted(own[o], np.arange(k.n)); cnt = np.bincount(own, minlength=k.n); k.spots = pick(P, o, st, cnt, q, S); k.st, k.sb = t[k.spots], b[k.spots]; mean_colour(study, k, T)
        # coarser levels: every 6th place or so stands for those about it
        k.level = [np.arange(k.n)]; k.nlev = [k.n]; k.up = []; Q, M_, q = k.P, k.N, k.r
        for l in range(1, LEVELS): s = darts(Q, M_, q * 2.4**l, np.random.default_rng(l).permutation(len(Q))); s = np.sort(s); k.up.append(nearest(Q, M_, Q[s], M_[s])); Q, M_, q = Q[s], M_[s], q[s]; k.nlev.append(len(s))
        k.t_places = time.time() - t0
        key = f'{study.S.name}-{T.name}-{k.n}-{d:.5g}-{walks}-{M}-{os.environ.get('KEY', 'v10')}-{np.round(T.mfp, 7)}-{np.round(T.color, 4)}-{V.shape}-{relief}-{seen}-{S if False else round(float(k.r.sum()), 6)}'.replace(' ', ''); import hashlib; k.path = f'{os.path.expanduser(os.environ.get("SCATTER_ROOT", "~/3d-scatter"))}/kept/{study.S.name}-{T.name}-{hashlib.md5(key.encode()).hexdigest()[:10]}.npz'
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


def tree(k):
    """All levels in one numbering, places first: parent of each, first number of each level, centres, radii, members' lists."""
    c, q, a = centres(k); base = np.r_[0, np.cumsum(k.nlev)]; up = np.full(base[-1], -1, np.int64)
    for l in range(LEVELS - 1): up[base[l]:base[l + 1]] = k.up[l] + base[l + 1]
    r = np.concatenate([np.full(k.nlev[l], 0.) + np.sqrt(a[l] / math.pi) for l in range(LEVELS)]); o = np.argsort(up[:base[-2]], kind='stable'); cnt = np.bincount(up[:base[-2]], minlength=base[-1]); return up, base.astype(np.int64), np.concatenate(c), r, np.r_[0, np.cumsum(cnt)].astype(np.int64), o.astype(np.int64), np.concatenate(a)
@nb.njit(parallel=True, cache=True)
def thin(rows, first, up, base, C, rad, kid0, kid, area, M, walks):
    """Dense rows (places, places, 3) to M entries each. It begins with the coarsest groups and opens, again and again, the one whose light is told worst. A group's light is the mean over its area, so what is told wrong is how far its members' weights are from their areas: the near side of a group sends more, and often it is the dark side. Less what chance alone makes of it. Nothing is left out: light from far behind may be all that a dark place gets."""
    R, n0 = rows.shape[0], rows.shape[1]; nt = base[-1]; idx = np.full((R, M), -1, np.int64); w = np.zeros((R, M, 3), np.float32); top = base[len(base) - 2]
    for r in nb.prange(R):
        g = np.zeros((nt, 3), np.float32); g[:n0] = rows[r]
        for j in range(top):
            for c in range(3): g[up[j], c] += g[j, c]
        s = g[:, 0] + g[:, 1] + g[:, 2]; at = np.empty(M, np.int64); pr = np.empty(M, np.float32); k = 0
        # by colour, each beside what the whole place gets in it: a dark red matters as much as a bright one
        whole = np.zeros(3)
        for j in range(top, nt):
            for c in range(3): whole[c] += g[j, c]
        bad = np.zeros(nt, np.float32)
        for j in range(n0, nt):
            if s[j] <= 0: continue
            for c in range(3):
                e = 0.
                for q in range(kid0[j], kid0[j + 1]): u = kid[q]; e += max(abs(g[u, c] - g[j, c] * area[u] / area[j]) - np.sqrt(1.5 * g[j, c] * area[u] / area[j] / walks), 0.)
                bad[j] += e / max(whole[c], 1e-6)
        # and by its size over its distance, however even its shares: half of it may lie in shadow
        p = C[first + r]; full = whole.sum()
        for j in range(n0, nt):
            if s[j] > 0: d = max(np.sqrt(((C[j] - p)**2).sum()), rad[j] * .5); bad[j] += .3 * s[j] / full * min(1., (rad[j] / d)**2)
        for l in range(1, len(base) - 2):  # what is wrong further down shows when a group is opened: a part of it counts already
            for j in range(base[l], base[l + 1]): bad[up[j]] += .5 * bad[j]
        for j in range(top, nt):
            if s[j] > 0 and k < M: at[k] = j; pr[k] = bad[j]; k += 1
        while True:
            b = -1; v = 0.
            for i in range(k):
                if pr[i] > v:
                    j = at[i]; n = 0
                    for q in range(kid0[j], kid0[j + 1]): n += s[kid[q]] > 0
                    if k + n - 1 <= M: v = pr[i]; b = i
                    else: pr[i] = 0
            if b < 0: break
            j = at[b]; f = True
            for q in range(kid0[j], kid0[j + 1]):
                u = kid[q]
                if s[u] <= 0: continue
                i = b if f else k
                if not f: k += 1
                f = False; at[i] = u; pr[i] = 0. if u < n0 else bad[u]
        for i in range(k): idx[r, i] = at[i]; w[r, i] = g[at[i]]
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
def gather_groups(r, b, k, G):
    """Adds the rows of places b.. to those of their groups, told by groups: what is far away is taken from there, where many more walks stand behind it."""
    from scipy.sparse import csr_matrix
    n = len(r); g = np.arange(b, b + n); q = r
    for l in range(1, LEVELS - 1): S = csr_matrix((np.ones(k.nlev[l - 1]), (np.arange(k.nlev[l - 1]), k.up[l - 1])), shape=(k.nlev[l - 1], k.nlev[l])).T; q = np.stack([S.dot(q[..., c].T).T for c in range(3)], 2); g = k.up[l - 1][g]; np.add.at(G[l], g, q)
def diffusion_length(c, mfp): s = 4.09712 + 4.20863 * c - np.sqrt(9.59217 + 41.6808 * c + 17.7126 * c * c); a = np.clip(1 - s * s, .02, .99999); return mfp / np.sqrt(np.maximum(1 - a**(2.44294 - .0215813 * a + .578637 / a), 1e-6))
def centres(k):
    c = [k.P]; q = [k.N]; a = [k.area]
    for l in range(1, LEVELS): up = k.up[l - 1]; n = k.nlev[l]; w = np.bincount(up, weights=a[-1], minlength=n); c.append(np.stack([np.bincount(up, weights=a[-1] * c[-1][:, i], minlength=n) for i in range(3)], 1) / w[:, None]); m = np.stack([np.bincount(up, weights=a[-1] * q[-1][:, i], minlength=n) for i in range(3)], 1); q.append(m / np.maximum(np.linalg.norm(m, axis=1, keepdims=True), 1e-9)); a.append(w)
    return c, q, a
def smooth_far(k, x, w, G, walks, length, tau=4.):
    """What a place takes from far away changes slowly from place to place: it comes from the rows of the groups about it, between them by distance; by channel, and only where a group is small beside the length over which light dies away in the medium."""
    from scipy.spatial import cKDTree
    c, q, a = centres(k); base = np.r_[0, np.cumsum(k.nlev)]; out = w.copy(); done = np.zeros((*x.shape, 3), bool); lev = np.searchsorted(base, np.maximum(x, 0), 'right') - 1
    for l in range(LEVELS - 2, 0, -1):
        D = k.d * 2.4**l; use = D * .55 < length
        if not use.any() or k.nlev[l] < 6: continue
        g = G[l] / np.maximum(np.bincount(root(k, 0, l), minlength=k.nlev[l]), 1)[:, None, None]; d, near = cKDTree(np.concatenate([c[l], q[l] * D], 1)).query(np.concatenate([k.P, k.N * D], 1), 6); s = np.maximum(1 - (d / (d[:, -1:] * 1.001 + 1e-12))**2, 0)**2 + 1e-9; s /= s.sum(1, keepdims=True)
        for m in range(0, l + 1):
            i, j = np.nonzero((x >= 0) & (lev == m)); e = x[i, j] - base[m]; far = np.linalg.norm(c[m][e] - k.P[i], axis=1) > tau * k.r[i] * 2.4**l; i, j, e = i[far], j[far], e[far]
            if not len(i): continue
            p = root(k, m, l)[e]; part = (a[m][e] / a[l][p])[:, None] if m < l else 1.; v = sum(g[near[i, h], p] * s[i, h][:, None] for h in range(6)) * part; ok = use[None] & ~done[i, j]; out[i, j] = np.where(ok, v, out[i, j]); done[i, j] |= ok
    # the groups say how far light is shared out, the place's own walks how much of it there is: as far as those are sure of it. Where they are few, those of the places about it say it with them
    A, B = (w * done).sum(1), (out * done).sum(1); e = 40. / walks; R = (A + e) / (B + e); return out * np.where(done, sure(k, R, 1.5 / (np.maximum(A, 0) + 3. / walks) / walks)[:, None], 1)
def sure(k, R, v, m=16, relative=False):
    """Values R at the places, each with the relative variance v of its walks: drawn to the mean of the places about it by as much as chance alone explains their difference."""
    from scipy.spatial import cKDTree
    if relative: v = v * R * R  # the variance as a part of the value's own square
    d, i = cKDTree(np.concatenate([k.P, k.N * k.r[:, None] * 2], 1)).query(np.concatenate([k.P, k.N * k.r[:, None] * 2], 1), min(m, k.n)); s = np.maximum(1 - (d / (d[:, -1:] * 1.001 + 1e-12))**2, 0)**2 + 1e-9; s = s[..., None]; g = s / v[i]; mean = (g * R[i]).sum(1) / g.sum(1); more = np.maximum((s * ((R[i] - mean[:, None])**2 - v[i])).sum(1) / s.sum(1), 0); more = (s * more[i]).sum(1) / s.sum(1); return mean + more / (more + v) * (R - mean)
def fine_points(k, V, F, finer=2.5):
    """Where the light that comes out is told finer than by the places: corners of the mesh, no nearer to each other than the places' distance / finer; eight spots about each."""
    from scipy.spatial import cKDTree
    w = np.unique(np.round(V, 9), axis=0, return_index=True, return_inverse=True); at, weld = w[1], w[2].reshape(-1); f = weld[F]; g = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]]); N = np.stack([np.bincount(f.ravel(), np.repeat(g[:, a], 3), len(at)) for a in range(3)], 1); N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-30); P = V[at]
    r = k.r[nearest(P, N, k.P, k.N)] / finer; ok = k.seen[nearest(P, N, k.P, k.N)]; o = np.random.default_rng(5).permutation(np.flatnonzero(ok)); q = np.sort(o[darts(P[o], N[o], r[o], np.arange(len(o)))]) if len(o) else o; c = np.argsort(f.ravel(), kind='stable'); n = np.bincount(f.ravel(), minlength=len(at)); q = q[n[q] > 0]; st = np.r_[0, np.cumsum(n)[:-1]]
    e = c[st[q][:, None] + np.arange(8)[None] % n[q][:, None]]; t, corner = e // 3, e % 3; b = np.full((len(q), 8, 3), .15); np.put_along_axis(b, corner[..., None], .7, 2); return dict(P=P[q], N=N[q], r=r[q], tri=t, b=b[..., 1:], weld=weld, all=P, allN=N, ok=ok)
def to_vertices(p, val):
    """Values at the fine points to all corners, by a smooth hat over the four nearest."""
    from scipy.spatial import cKDTree
    s = np.median(p['r']); d, i = cKDTree(np.concatenate([p['P'], p['N'] * s], 1)).query(np.concatenate([p['all'], p['allN'] * s], 1), min(4, len(p['P']))); d, i = d.reshape(len(d), -1), i.reshape(len(d), -1); w = np.maximum(1 - (d / (d[:, -1:] * 1.001 + 1e-12))**2, 0)**2 + 1e-6; w[d[:, 0] < 1e-9] = 0; w[d[:, 0] < 1e-9, 0] = 1; w /= w.sum(1, keepdims=True); out = (val[i] * w[..., None]).sum(1); out[~p['ok']] = 1; return out[p['weld']]
def read_at(k, Q, M, reach, val):
    """What the picture's reading would give at Q for values of the places: the same hat."""
    from scipy.spatial import cKDTree
    d, i = cKDTree(k.P).query(Q, min(48, k.n), workers=4); q = 1 - (d / reach[i])**2; c = np.einsum('ijk,ik->ij', k.N[i], M); t = np.clip((c - .1) / .5, 0, 1); w = np.where(q > 0, (q * q * t * t * (3 - 2 * t) + 1e-5 * q) / reach[i]**2, 0); a = w.sum(1); w[a <= 0, 0] = 1; return (val[i] * w[..., None]).sum(1) / w.sum(1)[:, None]
def root(k, m, l):
    g = np.arange(k.nlev[m])
    for i in range(m, l): g = k.up[i][g]
    return g
def grid(P, rho, side, seen, wide=6.):
    """For each cell of side `side`, by hash, the places whose reach `rho` touches it: a reader asks one cell. Places that no camera sees stand further apart and are found by cells `wide` times as large."""
    m = 1 << max(10, int(math.ceil(math.log2(len(P) * 8)))); H, J = [], []
    for z, sd, salt in ((True, side, 0), (False, side * wide, 1)):
        who = np.flatnonzero(seen == z)
        if not len(who): continue
        p, r = P[who], rho[who]; lo = np.floor((p - r[:, None]) / sd).astype(np.int64); hi = np.floor((p + r[:, None]) / sd).astype(np.int64); w = (hi - lo).max(0) + 1
        for x in range(w[0]):
            for y in range(w[1]):
                for v in range(w[2]):
                    c = lo + (x, y, v); j = np.flatnonzero((c <= hi).all(1))
                    if not len(j): continue
                    near = np.clip(p[j], c[j] * sd, (c[j] + 1) * sd); j = j[((near - p[j])**2).sum(1) < r[j]**2]; q = c[j].astype(np.uint32); H.append(((q[:, 0] * np.uint32(73856093)) ^ (q[:, 1] * np.uint32(19349663)) ^ (q[:, 2] * np.uint32(83492791)) ^ np.uint32(salt * 0x5bd1e995)) & np.uint32(m - 1)); J.append(who[j])
    H, J = np.concatenate(H), np.concatenate(J); o = np.argsort(H, kind='stable'); c = np.bincount(H, minlength=m); return np.stack([np.r_[0, np.cumsum(c)[:-1]], c], 1).astype(np.uint32), J[o], m
