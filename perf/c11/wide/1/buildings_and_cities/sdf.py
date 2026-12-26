"""Shapes as distance functions, and the mesh of one: numpy alone. Lengths are metres; a point set is n x 3, float32."""

import numpy as np

F = np.float32


def smin(a, b, k):
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.minimum(a, b) - h * h * k * 0.25


def smax(a, b, k):
    return -smin(-a, -b, k)


def length(v):
    return np.sqrt((v * v).sum(-1))


def clamp(x, a=0.0, b=1.0):
    return np.minimum(np.maximum(x, a), b)


def step(a, b, x):
    t = clamp((x - a) / (b - a))
    return t * t * (3 - 2 * t)


def ellipsoid(p, c, r):
    q = (p - np.asarray(c, F)) / np.asarray(r, F)
    k0 = length(q)
    k1 = length(q / np.asarray(r, F))
    return k0 * (k0 - 1) / np.maximum(k1, 1e-4)


def capsule(p, a, b, ra, rb=None):
    a, b = np.asarray(a, F), np.asarray(b, F)
    rb = ra if rb is None else rb
    ab = b - a
    t = clamp(((p - a) @ ab) / float(ab @ ab))
    return length(p - a - t[:, None] * ab) - (ra + (rb - ra) * t)


def chain(p, points, radii, k=0.2):
    d = None
    for a, b, ra, rb in zip(points, points[1:], radii, radii[1:]):
        e = capsule(p, a, b, ra, rb)
        d = e if d is None else smin(d, e, k)
    return d


def box(q, half, r=0.0):
    """`q` in the box's own axes."""
    e = np.abs(q) - (np.asarray(half, F) - r)
    return length(np.maximum(e, 0)) + np.minimum(e.max(-1), 0) - r


def frame(x, y, z):
    return np.stack([np.asarray(v, F) / np.linalg.norm(v) for v in (x, y, z)])


def wob(seed, *uv, scale=1.0, octaves=2):
    """A smooth wandering number about 0, some -1 to 1, of one, two or three coordinates."""
    rng = np.random.default_rng(seed)
    out, amp, total = 0.0, 1.0, 0.0
    for o in range(octaves):
        for _ in range(3):
            w = rng.normal(size=len(uv)) * (2.0 ** o) / scale
            ph = rng.uniform(0, 6.283)
            out = out + amp * np.sin(sum(F(wi) * u for wi, u in zip(w, uv)) + F(ph))
        total += amp * 1.7
        amp *= 0.5
    return out / total


def mesh(f, lo, hi, h, *, block=8, lipschitz=1.6, normal_eps=None):
    """The surface f = 0 inside a box, by surface nets on a grid of step `h`; only blocks near the surface are worked out.
    Gives points, triangles (counter-clockwise from outside) and normals."""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float)
    nb = np.ceil((hi - lo) / (h * block)).astype(int)
    n = nb * block + 1
    centre = lo + (np.stack(np.meshgrid(*(np.arange(k) for k in nb), indexing="ij"), -1).reshape(-1, 3) + 0.5) * block * h
    d = batched(f, centre.astype(F))
    near = np.abs(d) < block * h * 0.5 * 1.7321 * lipschitz + 0.3
    grid = np.full(n, np.nan, F)
    inside = np.repeat(np.repeat(np.repeat((d < 0).reshape(nb), block, 0), block, 1), block, 2)
    grid[:-1, :-1, :-1] = np.where(inside, F(-9), F(9))
    grid[-1], grid[:, -1], grid[:, :, -1] = 9, 9, 9
    off = np.stack(np.meshgrid(*(np.arange(block + 1),) * 3, indexing="ij"), -1).reshape(-1, 3)
    corner = np.stack(np.unravel_index(np.flatnonzero(near), nb), -1) * block
    at = (corner[:, None] + off[None]).reshape(-1, 3)
    code = np.ravel_multi_index(at.T, n)
    code = np.unique(code)
    at = np.stack(np.unravel_index(code, n), -1)
    grid.reshape(-1)[code] = batched(f, (lo + at * h).astype(F))
    v = grid
    s = v < 0
    # cells the surface passes through
    c = np.zeros(np.array(n) - 1, np.uint8)
    for i in (0, 1):
        for j in (0, 1):
            for k in (0, 1):
                c += s[i:n[0] - 1 + i, j:n[1] - 1 + j, k:n[2] - 1 + k]
    cells = np.flatnonzero((c > 0) & (c < 8))
    ci = np.stack(np.unravel_index(cells, c.shape), -1)
    where = np.full(c.shape, -1, np.int64)
    where.reshape(-1)[cells] = np.arange(len(cells))
    total, count = np.zeros((len(cells), 3)), np.zeros(len(cells))
    for axis in range(3):
        o1, o2 = [a for a in range(3) if a != axis]
        for p in (0, 1):
            for q in (0, 1):
                a = ci.copy()
                a[:, o1] += p
                a[:, o2] += q
                b = a.copy()
                b[:, axis] += 1
                va, vb = v[tuple(a.T)], v[tuple(b.T)]
                cross = (va < 0) != (vb < 0)
                t = np.where(cross, va / np.where(cross, va - vb, 1), 0)
                pt = a.astype(float)
                pt[:, axis] += t
                total[cross] += pt[cross]
                count += cross
    points = lo + total / count[:, None] * h
    faces = []
    for axis in range(3):
        o1, o2 = (axis + 1) % 3, (axis + 2) % 3
        sl_a = [slice(None)] * 3
        sl_a[axis] = slice(0, n[axis] - 1)
        sl_b = [slice(None)] * 3
        sl_b[axis] = slice(1, n[axis])
        A, B = s[tuple(sl_a)], s[tuple(sl_b)]
        e = np.stack(np.nonzero(A != B), -1)
        e = e[(e[:, o1] > 0) & (e[:, o2] > 0) & (e[:, o1] < n[o1] - 1) & (e[:, o2] < n[o2] - 1)]
        out = A[tuple(e.T)]  # inside first: the normal is along +axis
        quad = []
        for p, q in ((-1, -1), (0, -1), (0, 0), (-1, 0)):
            g = e.copy()
            g[:, o1] += p
            g[:, o2] += q
            quad.append(where[tuple(g.T)])
        quad = np.stack(quad, -1)
        quad = np.where(out[:, None], quad, quad[:, ::-1])
        quad = quad[(quad >= 0).all(1)]
        faces += [quad[:, [0, 1, 2]], quad[:, [0, 2, 3]]]
    faces = np.vstack(faces)
    eps = h * 0.4 if normal_eps is None else normal_eps
    # onto the surface
    for _ in range(2):
        val, g = value_and_gradient(f, points, eps)
        points = points - np.clip(val / np.maximum((g * g).sum(1), 0.2), -0.5 * h, 0.5 * h)[:, None] * g
    _, g = value_and_gradient(f, points, eps)
    return points, faces, g / np.maximum(np.linalg.norm(g, axis=1, keepdims=True), 1e-6)


def value_and_gradient(f, points, eps):
    p = points.astype(F)
    v = batched(f, p)
    g = np.empty((len(p), 3))
    for k in range(3):
        e = np.zeros(3, F)
        e[k] = eps
        g[:, k] = (batched(f, p + e).astype(float) - batched(f, p - e)) / (2 * eps)
    return v.astype(float), g


def batched(f, p, size=400_000):
    return np.concatenate([f(p[i:i + size]) for i in range(0, len(p), size)]) if len(p) else np.zeros(0, F)


def openness(f, points, normals, reach=(0.25, 0.7, 1.6)):
    """1 on what stands free, less in folds: how far the surface is from points in front of it."""
    out = np.zeros(len(points))
    p, n = points.astype(F), normals.astype(F)
    for r in reach:
        out += np.clip(batched(f, p + F(r) * n) / r, 0, 1)
    return out / len(reach)


def softened(p, t, *also, times=2, move=.5):
    """Points, and other numbers of theirs, drawn towards the mean of their neighbours."""
    e = np.vstack([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]])
    a, b = np.concatenate([e[:, 0], e[:, 1]]), np.concatenate([e[:, 1], e[:, 0]])
    count = np.maximum(np.bincount(a, minlength=len(p)), 1)[:, None]
    cols = np.column_stack([p, *also])
    for _ in range(times):
        mean = np.stack([np.bincount(a, cols[b, k], minlength=len(p)) for k in range(cols.shape[1])], 1) / count
        cols = cols + move * (mean - cols)
    return cols
