"""Shapes the scene is made of, in numpy: lumpy protein surfaces, a cell's skin, and the ways things travel."""
import math

import numpy as np

import palladion as P

TAU = 2 * math.pi
R = 10.0  # the cell's radius; its middle is the origin and the antibody lands on top of it


# ------------------------------------------------------------------------------------------------ noise
def _hash(i, j, k, s):
    n = (i * 374761393 + j * 668265263 + k * 2147483647 + s * 1274126177) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1103515245) & 0xFFFFFFFF
    n = ((n ^ (n >> 16)) * 2654435761) & 0xFFFFFFFF
    return ((n ^ (n >> 15)) & 0xFFFFFF) / 16777215.0


def noise(p, seed=0):
    """A smooth field from -1 to 1 over points (n x 3), one lump a unit."""
    f = np.floor(p)
    i = f.astype(np.int64)
    t = p - f
    t = t * t * t * (t * (t * 6 - 15) + 10)
    v = 0.0
    for a in (0, 1):
        for b in (0, 1):
            for c in (0, 1):
                w = (t[:, 0] if a else 1 - t[:, 0]) * (t[:, 1] if b else 1 - t[:, 1]) * (t[:, 2] if c else 1 - t[:, 2])
                v = v + w * _hash(i[:, 0] + a, i[:, 1] + b, i[:, 2] + c, seed)
    return 2 * v - 1


def blebs(p, seed, low, high, share):
    """Round bumps thrown over space, one in some cells of the unit lattice: how high the highest stands at each point."""
    i = np.floor(p).astype(np.int64)
    best = np.zeros(len(p))
    for a in (-1, 0, 1):
        for b in (-1, 0, 1):
            for c in (-1, 0, 1):
                q = i + (a, b, c)
                h = [_hash(q[:, 0], q[:, 1], q[:, 2], seed + k) for k in range(5)]
                at = q + np.stack(h[:3], 1)
                r = np.where(h[4] < share, low + (high - low) * h[3], 0)
                d2 = ((p - at) ** 2).sum(1)
                best = np.maximum(best, np.maximum(r - d2 / np.maximum(r, 1e-6), 0) * (r > 0))
    return best


def relief(d):
    """How far the cell's skin stands out from its ball, in the directions `d` (unit, n x 3)."""
    p = d * R
    calm = np.clip(np.linalg.norm(p - (0, 0, R), axis=1) / 1.6, 0.0, 1.0)  # smooth where the antibody lands
    calm = calm * calm * (3 - 2 * calm)
    warp = np.stack([noise(p * 0.55 + 7.3, 11), noise(p * 0.55 + 19.1, 12), noise(p * 0.55 + 31.7, 13)], 1)
    q = p + 0.55 * warp
    h = 0.42 * noise(p * 0.23, 1) + 0.16 * noise(q * 0.6, 2)
    folds = 1 - np.abs(noise(q * 0.95, 3))
    h += 0.20 * (folds ** 3 - 0.3)
    h += (0.62 * blebs(q * 0.62, 21, 0.25, 0.75, 0.55) + 0.34 * blebs(q * 1.35, 41, 0.25, 0.7, 0.55)) * (0.25 + 0.75 * calm)
    h = h * (0.12 + 0.88 * calm)
    h += 0.030 * noise(q * 3.1, 4) + 0.012 * noise(q * 7.7, 5)
    return h


def skin_at(d):
    """The skin's points in the directions `d`, and which way it faces there."""
    d = d / np.linalg.norm(d, axis=1)[:, None]
    u = np.cross(d, (0.0, 1.0, 0.0))
    u /= np.linalg.norm(u, axis=1)[:, None]
    v = np.cross(d, u)
    e = 0.004
    at = lambda w: w / np.linalg.norm(w, axis=1)[:, None]  # noqa: E731
    a, b, c = at(d), at(d + e * u), at(d + e * v)
    pa, pb, pc = (w * (R + relief(w))[:, None] for w in (a, b, c))
    n = np.cross(pb - pa, pc - pa)
    n /= np.linalg.norm(n, axis=1)[:, None]
    return pa, n * np.sign((n * d).sum(1))[:, None]


@P.cached
def feet(count, seed, version=1):
    """Places all over the cell, no two close together: directions, and a random number each."""
    k = np.arange(count) + 0.5
    z = 1 - 2 * k / count
    a = k * TAU * 0.6180339887498949
    r = np.sqrt(1 - z * z)
    d = np.stack([r * np.cos(a), r * np.sin(a), z], 1)
    rng = np.random.default_rng(seed)
    d += rng.normal(0, 0.62 / math.sqrt(count), d.shape)
    return d / np.linalg.norm(d, axis=1)[:, None], rng.uniform(0, 1, (count, 6))


@P.cached
def cell_skin(rings, around, reach, spots, turn, version=3):
    """The skin as a net of rings about the landing place, fine there and coarse far away, down to `reach` degrees.

    With each point come its distance to the nearest of the `spots` (directions) and that one's number from 0 to 1."""
    x = np.linspace(0, 1, rings)
    first = 0.16
    theta = first / R * (np.exp(x * math.log(1 + math.radians(reach) * R / first)) - 1)
    phi = np.arange(around) * TAU / around
    th, ph = np.meshgrid(theta[1:], phi, indexing="ij")
    ph = ph + 0.5 * TAU / around * (np.arange(rings - 1)[:, None] % 2)
    d = np.stack([np.sin(th) * np.cos(ph), np.sin(th) * np.sin(ph), np.cos(th)], -1).reshape(-1, 3)
    d = np.vstack([d, [[0, 0, 1.0]]])
    p, n = [], []
    for part in np.array_split(d, max(1, len(d) // 100000)):
        a, b = skin_at(part + (part[:, :1] == 0) * 1e-9)
        p.append(a), n.append(b)
    p, n = np.vstack(p), np.vstack(n)
    i, j = np.meshgrid(np.arange(rings - 2), np.arange(around), indexing="ij")
    a, b = i * around + j, i * around + (j + 1) % around
    odd = (i % 2 == 1)
    c, e = a + around, b + around
    t = np.where(odd[..., None, None], np.stack([np.stack([a, c, e], -1), np.stack([a, e, b], -1)], -2),
                 np.stack([np.stack([a, c, b], -1), np.stack([b, c, e], -1)], -2)).reshape(-1, 3)
    last = len(p) - 1
    cap = np.stack([np.full(around, last), np.arange(around), (np.arange(around) + 1) % around], 1)
    near, which = nearest(d, spots)
    return p, np.vstack([t, cap]), n, np.stack([np.minimum(near * R, 9.0), turn[which]], 1)


@P.cached
def ever_seen(points, eyes, ahead, aside, above, k, room, lift=0.0, version=2):
    """Which points come into the picture at any of these moments, or within `room` of its edge (in the frame's units), and
    are not hidden behind the cell; `lift`: how high what stands there is."""
    r = np.linalg.norm(points, axis=1)
    p = points * (1 + lift / r)[:, None]
    seen = np.zeros(len(p), bool)
    for e, f, s, u in zip(eyes, ahead, aside, above):
        q = p - e
        z = q @ f
        far = np.linalg.norm(e)
        low = R - 0.75
        horizon = math.sqrt(max(far * far - low * low, 0)) + np.sqrt(np.maximum((p * p).sum(1) - low * low, 0))
        flat = np.maximum(z, 0.02) * k
        seen |= (z > 0.02) & (np.linalg.norm(q, axis=1) < horizon) & (np.abs(q @ s) < flat * (7.12 + room)) & (np.abs(q @ u) < flat * (4 + room))
    return seen


def only(shape, keep):
    """The part of a mesh whose triangles have a corner in `keep`."""
    p, t, n, uv = shape
    t = t[keep[t].any(1)]
    used = np.zeros(len(p), bool)
    used[t] = True
    new = np.cumsum(used) - 1
    return p[used], new[t], n[used], uv[used]


def nearest(d, spots, cell=0.045):
    """For each direction the nearest of `spots`, by a grid of cells of the unit cube."""
    key = lambda q: ((q[:, 0] + 40) * 100003 + (q[:, 1] + 40)) * 100003 + (q[:, 2] + 40)  # noqa: E731
    si = np.floor(spots / cell).astype(np.int64)
    ks = key(si)
    order = np.argsort(ks, kind="stable")
    ks = ks[order]
    di = np.floor(d / cell).astype(np.int64)
    best, which = np.full(len(d), 1e9), np.zeros(len(d), np.int64)
    for a in (-1, 0, 1):
        for b in (-1, 0, 1):
            for c in (-1, 0, 1):
                k = key(di + (a, b, c))
                lo, hi = np.searchsorted(ks, k), np.searchsorted(ks, k, "right")
                for m in range(int((hi - lo).max())):
                    on = lo + m < hi
                    s = order[lo[on] + m]
                    dist = np.linalg.norm(d[on] - spots[s], axis=1)
                    better = dist < best[on]
                    w = np.flatnonzero(on)[better]
                    best[w], which[w] = dist[better], s[better]
    return best, which


# ------------------------------------------------------------------------------------------------ proteins
def lumps(domains, count, size, seed):
    """Atoms as balls: each domain (middle, half axes, tint) filled with `count` of them, evenly."""
    rng = np.random.default_rng(seed)
    at, tint = [], []
    for middle, axes, colour, *n in domains:
        n = int(count * (n[0] if n else 1))
        k = np.arange(n) + 0.5
        z = 1 - 2 * k / n
        a = k * TAU * 0.618034 + rng.uniform(0, TAU)
        r = np.sqrt(1 - z * z)
        q = np.stack([r * np.cos(a), r * np.sin(a), z], 1) * (0.72 + 0.28 * rng.uniform(0, 1, (n, 1)))
        q = np.vstack([q, q[::3] * 0.45])
        at.append(np.asarray(middle) + q * axes + rng.normal(0, 0.12 * size, q.shape))
        tint += [colour] * len(q)
    return np.vstack(at), np.array(tint, float), np.full(len(tint), size) * rng.uniform(0.8, 1.2, len(tint))


@P.cached
def protein(domains, count, size, step, seed, soft=2.2, version=4):
    """The surface round the atoms of `domains`: points, triangles, normals, and for each point how open it lies (1) or deep
    in a fold (0), and its domain's tint."""
    at, tint, r = lumps(domains, count, size, seed)
    pad = 2.2 * size
    lo, hi = at.min(0) - pad, at.max(0) + pad
    shape = np.ceil((hi - lo) / step).astype(int) + 1
    f = np.zeros(shape)
    reach = np.ceil(2.1 * r / step).astype(int)
    for c, q, m in zip(at, r, reach):
        mid = np.round((c - lo) / step).astype(int)
        a, b = np.maximum(mid - m, 0), np.minimum(mid + m + 1, shape)
        g = [(lo[k] + step * np.arange(a[k], b[k]) - c[k]) ** 2 for k in range(3)]
        d2 = g[0][:, None, None] + g[1][None, :, None] + g[2][None, None, :]
        f[a[0]:b[0], a[1]:b[1], a[2]:b[2]] += np.exp(-soft * (d2 / (q * q) - 1))
    p, t = net(1 - f, lo, step)
    # the field's own slope is the normal; how much lies outside a point says how shut in it is
    n, deep, colour = np.zeros_like(p), np.zeros(len(p)), np.zeros(len(p))
    for part in np.array_split(np.arange(len(p)), max(1, len(p) // 4000)):
        away = p[part][:, None] - at
        d2 = (away ** 2).sum(-1)
        w = np.exp(-soft * (d2 / (r * r) - 1))
        g = (w[..., None] * away / (r * r)[:, None]).sum(1)
        g /= np.linalg.norm(g, axis=1)[:, None]
        n[part] = g
        colour[part] = (w * tint).sum(1) / w.sum(1)
        out = p[part] + 1.7 * size * g
        o2 = ((out[:, None] - at) ** 2).sum(-1)
        far = p[part] + 4.5 * size * g
        q2 = ((far[:, None] - at) ** 2).sum(-1)
        deep[part] = 0.75 * np.exp(-o2 / (1.3 * size) ** 2).sum(1) + 0.30 * np.exp(-q2 / (3.0 * size) ** 2).sum(1)
    return p, t, n, np.stack([np.clip(1.12 * np.exp(-0.55 * deep), 0, 1), colour], 1)


def net(f, lo, step):
    """The surface where the grid `f` goes through zero, negative inside: a point a cell, a square an edge."""
    m = np.array(f.shape) - 1
    corner = np.array([(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)])
    pick = lambda o: f[o[0]:m[0] + o[0], o[1]:m[1] + o[1], o[2]:m[2] + o[2]]  # noqa: E731
    total, hits = np.zeros((*m, 3)), np.zeros(tuple(m))
    for a in corner:
        for axis in range(3):
            if a[axis]:
                continue
            b = a.copy()
            b[axis] = 1
            fa, fb = pick(a), pick(b)
            crossed = (fa < 0) != (fb < 0)
            s = np.where(crossed, fa / np.where(crossed, fa - fb, 1), 0)[..., None]
            total += np.where(crossed[..., None], a + s * (b - a), 0)
            hits += crossed
    cell = np.full(tuple(m), -1)
    inside = hits > 0
    cell[inside] = np.arange(inside.sum())
    points = lo + step * (np.argwhere(inside) + total[inside] / hits[inside][:, None])
    triangles = []
    for axis in range(3):
        u, v = (axis + 1) % 3, (axis + 2) % 3
        at = np.argwhere((np.take(f, range(m[axis]), axis) < 0) != (np.take(f, range(1, m[axis] + 1), axis) < 0))
        at = at[(at[:, u] > 0) & (at[:, v] > 0) & (at[:, u] < m[u]) & (at[:, v] < m[v])]
        du, dv = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[v]
        q = np.stack([cell[tuple((at - s).T)] for s in (du + dv, dv, 0 * du, du)], 1)
        back = f[tuple(at.T)] >= 0
        q[back] = q[back][:, ::-1]
        triangles += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
    return points, np.vstack(triangles)


# ------------------------------------------------------------------------------------------------ putting things together
def frame_about(n, angle):
    """Rotations (k x 3 x 3) whose third column is `n` (unit), turned about it by `angle`."""
    n = np.atleast_2d(n)
    e = np.where(np.abs(n[:, 1:2]) < 0.9, [[0.0, 1.0, 0.0]], [[1.0, 0.0, 0.0]])
    y = e - n * (e * n).sum(1)[:, None]
    y /= np.linalg.norm(y, axis=1)[:, None]
    x = np.cross(y, n)
    c, s = np.cos(angle)[:, None], np.sin(angle)[:, None]
    return np.stack([c * x + s * y, c * y - s * x, n], 2)


def alone(shape):
    """One protein by itself, its second uv number as `planted` writes it."""
    p, t, n, uv = shape
    return p, t, n, uv * (1, .98)


@P.cached
def other_cell(seed, rings=150, around=230, version=1):
    """Another cell as a ball of radius 1 with folds and blebs, and places all over it for receptors: `(points, triangles, normals), feet, up`."""
    def out(d):
        p = d * 10 + seed * 37.7
        q = p + 0.55 * np.stack([noise(p * 0.55 + 7.3, 11), noise(p * 0.55 + 19.1, 12), noise(p * 0.55 + 31.7, 13)], 1)
        h = 0.55 * noise(p * 0.21, 1) + 0.18 * noise(q * 0.6, 2) + 0.22 * ((1 - np.abs(noise(q * 0.95, 3))) ** 3 - 0.3)
        return 1 + (h + 0.8 * blebs(q * 0.6, 21, 0.25, 0.8, 0.6) + 0.34 * blebs(q * 1.3, 41, 0.25, 0.7, 0.55)) / 10

    th = np.linspace(0.004, math.pi - 0.004, rings)
    ph = np.arange(around) * TAU / around
    t, f = np.meshgrid(th, ph, indexing="ij")
    d = np.stack([np.sin(t) * np.cos(f), np.sin(t) * np.sin(f), np.cos(t)], -1).reshape(-1, 3)
    p = d * out(d)[:, None]
    i, j = np.meshgrid(np.arange(rings - 1), np.arange(around), indexing="ij")
    a, b = i * around + j, i * around + (j + 1) % around
    faces = np.stack([np.stack([a, a + around, b + around], -1), np.stack([a, b + around, b], -1)], -2).reshape(-1, 3)
    c = np.cross(p[faces[:, 1]] - p[faces[:, 0]], p[faces[:, 2]] - p[faces[:, 0]])
    n = np.zeros_like(p)
    for k in range(3):
        for x in range(3):
            n[:, x] += np.bincount(faces[:, k], c[:, x], len(p))
    n /= np.linalg.norm(n, axis=1)[:, None]
    spots, _ = feet(1500, 7 + seed)
    return (p, faces, n), spots * out(spots)[:, None], spots


@P.cached
def planted(shape, places, turns, sizes, tags, version=2):
    """One mesh of many copies of `shape`, each turned, sized and placed; `tags` (or None) takes the place of its second uv number
    (its whole part), so that a shader can tell them apart."""
    p, t, n, uv = shape
    k, m = len(places), len(p)
    points = (np.einsum("kij,mj->kmi", turns, p) * sizes[:, None, None] + places[:, None]).reshape(-1, 3)
    normals = np.einsum("kij,mj->kmi", turns, n).reshape(-1, 3)
    faces = (t[None] + m * np.arange(k)[:, None, None]).reshape(-1, 3)
    uvs = np.tile(uv, (k, 1))
    uvs[:, 1] = np.repeat(tags, m) + 0.98 * uvs[:, 1]
    return points, faces, normals, uvs


def quaternion_of(m):
    """A rotation matrix (or many) as x, y, z, w."""
    m = np.asarray(m)
    single = m.ndim == 2
    m = m[None] if single else m
    w = np.sqrt(np.maximum(0, 1 + m[:, 0, 0] + m[:, 1, 1] + m[:, 2, 2])) / 2
    x = np.copysign(np.sqrt(np.maximum(0, 1 + m[:, 0, 0] - m[:, 1, 1] - m[:, 2, 2])) / 2, m[:, 2, 1] - m[:, 1, 2])
    y = np.copysign(np.sqrt(np.maximum(0, 1 - m[:, 0, 0] + m[:, 1, 1] - m[:, 2, 2])) / 2, m[:, 0, 2] - m[:, 2, 0])
    z = np.copysign(np.sqrt(np.maximum(0, 1 - m[:, 0, 0] - m[:, 1, 1] + m[:, 2, 2])) / 2, m[:, 1, 0] - m[:, 0, 1])
    q = np.stack([x, y, z, w], 1)
    q /= np.linalg.norm(q, axis=1)[:, None]
    return q[0] if single else q


def times(a, b):
    """The turn `b`, then the turn `a`, as quaternions x, y, z, w (arrays or expressions)."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * x * (x * (6 * x - 15) + 10)


# ------------------------------------------------------------------------------------------------ what the proteins are
def antibody_domains():
    """An immunoglobulin with its stem up and its two arms down and out, 1 from the hinge being about its height and a half."""
    out = []
    for s in (-1, 1):  # the stem: two chains, two domains each
        out.append(((s * 0.072, s * 0.02, 0.165), (0.062, 0.058, 0.082), 0.0))
        out.append(((s * 0.066, -s * 0.03, 0.335), (0.070, 0.062, 0.085), 0.05))
        out.append(((s * 0.025, 0, 0.055), (0.022, 0.022, 0.05), 0.0, 0.25))  # the hinge
        a = math.radians(57 if s > 0 else 61)
        along = np.array([s * math.sin(a), 0.06 * s, -math.cos(a)])
        along /= np.linalg.norm(along)
        aside = np.cross(along, (0.35 * s, 1, 0.1))
        aside /= np.linalg.norm(aside)
        for k, (far, tint) in enumerate(((0.155, 0.35), (0.335, 1.0))):
            for q in (-1, 1):  # heavy and light chain side by side
                m = along * (far + 0.012 * q) + aside * (0.058 * q) + np.array([0, 0.018 * q * (1 - 2 * k), 0])
                out.append((tuple(m), (0.062, 0.060, 0.074), tint - (0.18 if q > 0 and k == 0 else 0)))
        out.append((tuple(along * 0.05), (0.03, 0.03, 0.03), 0.1, 0.25))
    return tuple((tuple(float(x) for x in m), a, float(t), *n) for m, a, t, *n in out)


def receptor_domains():
    """A growth receptor's outer part: a neck out of the skin, then a hooked head with an open top."""
    return (((0, 0, 0.0), (0.030, 0.030, 0.06), 0.0, 0.5), ((0.004, 0.004, 0.085), (0.036, 0.034, 0.055), 0.1, 0.7),
            ((0.022, 0, 0.165), (0.044, 0.040, 0.050), 0.35, 0.8), ((0.052, 0.006, 0.235), (0.050, 0.046, 0.052), 0.7, 0.9),
            ((-0.034, -0.006, 0.245), (0.054, 0.050, 0.048), 0.85, 1.0), ((-0.074, 0.004, 0.292), (0.036, 0.042, 0.040), 1.0, 0.7),
            ((0.062, 0, 0.300), (0.032, 0.038, 0.036), 1.0, 0.6))


def stub_domains():
    """A small protein that carries sugar: a bud on a short stalk."""
    return (((0, 0, 0.0), (0.020, 0.020, 0.04), 0.2, 0.4), ((0, 0, 0.075), (0.048, 0.046, 0.044), 0.6, 1.0), ((0.03, 0.02, 0.12), (0.030, 0.030, 0.028), 0.9, 0.6))
