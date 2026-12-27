"""Carving by distance: shapes as functions of space, melted together, and the net of points on their skin."""
import numpy as np


def ball(p, c, r):
    """An ellipsoid."""
    r = np.broadcast_to(np.asarray(r, float), (3,))
    q = (p - np.asarray(c, float))
    k0 = np.linalg.norm(q/r, axis=-1); k1 = np.linalg.norm(q/r**2, axis=-1)
    return np.where(k1 > 1e-9, k0*(k0 - 1)/np.maximum(k1, 1e-9), -r.min())


def rod(p, a, b, ra, rb=None):
    a, b = np.asarray(a, float), np.asarray(b, float)
    rb = ra if rb is None else rb
    ab = b - a
    t = np.clip(((p - a) @ ab)/(ab @ ab), 0, 1)
    return np.linalg.norm(p - a - t[..., None]*ab, axis=-1) - (ra + (rb - ra)*t)


def chain(p, points, radii, k=.05):
    d = None
    for a, b, ra, rb in zip(points, points[1:], radii, radii[1:]):
        e = rod(p, a, b, ra, rb)
        d = e if d is None else melt(d, e, k)
    return d


def melt(a, b, k):
    h = np.clip(.5 + .5*(b - a)/k, 0, 1)
    return b + (a - b)*h - k*h*(1 - h)


def cut(a, b, k):
    """a without b."""
    return -melt(-a, b, k)


def net(f, lo, hi, step, chunk=48):
    """Surface nets: a point in each cell that the skin goes through, a square across each edge that it crosses."""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float)
    n = np.ceil((hi - lo)/step).astype(int) + 1
    ax = [lo[k] + step*np.arange(n[k]) for k in range(3)]
    d = np.empty(n, np.float32)
    for i in range(0, n[0], chunk):
        g = np.stack(np.meshgrid(ax[0][i:i + chunk], ax[1], ax[2], indexing="ij"), -1)
        d[i:i + chunk] = f(g)
    s = d < 0
    c = [s[a:n[0] - 1 + a, b:n[1] - 1 + b, e:n[2] - 1 + e] for a in (0, 1) for b in (0, 1) for e in (0, 1)]
    total = sum(q.astype(np.int8) for q in c)
    cells = np.argwhere((total > 0) & (total < 8))
    index = np.full(n - 1, -1, np.int64); index[tuple(cells.T)] = np.arange(len(cells))
    acc, cnt = np.zeros((len(cells), 3)), np.zeros(len(cells))
    corners = np.array([(a, b, e) for a in (0, 1) for b in (0, 1) for e in (0, 1)])
    for i in range(8):
        for k in range(3):
            if corners[i][k]:
                continue
            j = corners[i].copy(); j[k] = 1
            p, q = d[tuple((cells + corners[i]).T)], d[tuple((cells + j).T)]
            x = (p < 0) != (q < 0)
            t = np.where(x, p/np.where(x, p - q, 1), 0)
            w = np.repeat(corners[i][None].astype(float), len(cells), 0); w[:, k] += t
            acc[x] += w[x]; cnt += x
    v = lo + step*(cells + acc/cnt[:, None])
    faces = []
    for k in range(3):
        u, w = (k + 1) % 3, (k + 2) % 3
        a = np.take(s, range(0, n[k] - 1), k); b = np.take(s, range(1, n[k]), k)
        e = np.argwhere(a != b)
        e = e[(e[:, u] > 0) & (e[:, w] > 0) & (e[:, u] < n[u] - 1) & (e[:, w] < n[w] - 1)]
        out = a[tuple(e.T)]
        du, dw = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[w]
        q = np.stack([index[tuple((e - i*du - j*dw).T)] for i, j in ((0, 0), (1, 0), (1, 1), (0, 1))], 1)
        q[~out] = q[~out][:, ::-1]
        faces += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
    faces = np.concatenate(faces); faces = faces[(faces >= 0).all(1)]
    h = .6*step
    g = np.stack([f(v + h*np.eye(3)[k]) - f(v - h*np.eye(3)[k]) for k in range(3)], -1)
    return v, faces, g/np.maximum(np.linalg.norm(g, axis=-1, keepdims=True), 1e-9)
