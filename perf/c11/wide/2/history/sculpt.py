"""Shapes for the river, out of numpy alone: a body is a sum of soft primitives (a signed distance), and a mesh is drawn round it."""

import os

for _n in ("OPENBLAS_NUM_THREADS", "OMP_NUM_THREADS", "MKL_NUM_THREADS"):
    os.environ.setdefault(_n, "2")          # the machine is shared

import numpy as np  # noqa: E402


# -- distances ---------------------------------------------------------------------------------
def limb(p, a, b, ra, rb):
    """A rod from `a` to `b` whose radius goes from `ra` to `rb`."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    ab = b - a
    t = np.clip(((p - a) @ ab) / max(ab @ ab, 1e-9), 0, 1)
    return np.linalg.norm(p - a - t[:, None]*ab, axis=1) - (ra + (rb - ra)*t)


def egg(p, c, r, turn=None):
    q = p - np.asarray(c, float)
    if turn is not None:
        q = q @ np.asarray(turn)
    r = np.asarray(r, float)
    k0, k1 = np.linalg.norm(q/r, axis=1), np.linalg.norm(q/r**2, axis=1)
    return k0*(k0 - 1)/np.maximum(k1, 1e-9)


def block(p, c, half, soft=0.0, turn=None):
    q = p - np.asarray(c, float)
    if turn is not None:
        q = q @ np.asarray(turn)
    q = np.abs(q) - np.asarray(half, float) + soft
    return np.linalg.norm(np.maximum(q, 0), axis=1) + np.minimum(q.max(axis=1), 0) - soft


def melt(*d, k=.04):
    out = d[0]
    for e in d[1:]:
        h = np.maximum(k - np.abs(out - e), 0)/k
        out = np.minimum(out, e) - h*h*k*.25
    return out


def carve(a, b, k=.02):
    return -melt(-a, b, k=k)


def rot(axis, angle):
    """The matrix that turns by `angle` about an axis, 'x', 'y' or 'z'."""
    c, s = np.cos(angle), np.sin(angle)
    return np.array({"x": [[1, 0, 0], [0, c, -s], [0, s, c]], "y": [[c, 0, s], [0, 1, 0], [-s, 0, c]], "z": [[c, -s, 0], [s, c, 0], [0, 0, 1]]}[axis])


# -- noise -------------------------------------------------------------------------------------
_G = np.random.default_rng(11).uniform(-1, 1, (32, 32, 32))


def noise(p, scale=1.0, octaves=3):
    p = np.asarray(p, float)/scale
    out, amp = np.zeros(len(p)), 1.0
    for _ in range(octaves):
        i = np.floor(p).astype(int)
        f = p - i
        f = f*f*(3 - 2*f)
        v = 0
        for dx in (0, 1):
            for dy in (0, 1):
                for dz in (0, 1):
                    w = (f[:, 0] if dx else 1 - f[:, 0])*(f[:, 1] if dy else 1 - f[:, 1])*(f[:, 2] if dz else 1 - f[:, 2])
                    v = v + w*_G[(i[:, 0] + dx) % 32, (i[:, 1] + dy) % 32, (i[:, 2] + dz) % 32]
        out += amp*v
        amp *= .5
        p = p*2.03 + 7.1
    return out


# -- a mesh round a distance -------------------------------------------------------------------
def skin(f, low, high, cell):
    """Surface nets: one point in each cell that the surface goes through, and a face across each edge that it cuts."""
    low, high = np.asarray(low, float), np.asarray(high, float)
    n = np.ceil((high - low)/cell).astype(int) + 1
    # Coarse first: only what lies near the surface is worked out finely.
    big = 6
    m = np.ceil(n/big).astype(int) + 1
    g = np.stack(np.meshgrid(*(low[k] + cell*big*np.arange(m[k]) for k in range(3)), indexing="ij"), -1)
    near = np.abs(f(g.reshape(-1, 3))).reshape(m) < cell*big*2.2
    d = np.full(n, 1e3)
    sel = np.stack(np.meshgrid(*(np.arange(v) for v in n), indexing="ij"), -1).reshape(-1, 3)
    c = np.round(sel/big).astype(int)
    want = near[c[:, 0], c[:, 1], c[:, 2]]
    sel = sel[want]
    val = np.concatenate([f(low + cell*q) for q in np.array_split(sel, max(1, len(sel)//400000))])
    d[sel[:, 0], sel[:, 1], sel[:, 2]] = val
    known = d < 500
    inside = (d < 0) & known
    # cells
    corners = [(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)]
    cut = lambda a, o: a[o[0]:n[0] - 1 + o[0], o[1]:n[1] - 1 + o[1], o[2]:n[2] - 1 + o[2]]
    count = sum(cut(inside, o).astype(np.int8) for o in corners)
    ok = np.logical_and.reduce([cut(known, o) for o in corners])
    cells = np.argwhere((count > 0) & (count < 8) & ok)
    number = np.full(n - 1, -1)
    number[cells[:, 0], cells[:, 1], cells[:, 2]] = np.arange(len(cells))
    total, times = np.zeros((len(cells), 3)), np.zeros(len(cells))
    for a in corners:
        for axis in range(3):
            if a[axis]:
                continue
            b = list(a)
            b[axis] = 1
            da, db = (d[cells[:, 0] + o[0], cells[:, 1] + o[1], cells[:, 2] + o[2]] for o in (a, b))
            x = (da < 0) != (db < 0)
            t = np.where(x, da/np.where(x, da - db, 1), 0)
            place = np.tile(np.array(a, float), (len(cells), 1))
            place[:, axis] += t
            total += place*x[:, None]
            times += x
    v = low + cell*(cells + total/times[:, None])
    faces = []
    for axis in range(3):
        u, w = (axis + 1) % 3, (axis + 2) % 3
        step = np.eye(3, dtype=int)
        a = inside[:-1 if axis == 0 else None, :-1 if axis == 1 else None, :-1 if axis == 2 else None]
        b = inside[1 if axis == 0 else 0:, 1 if axis == 1 else 0:, 1 if axis == 2 else 0:]
        e = np.argwhere(a != b)
        e = e[(e[:, u] > 0) & (e[:, w] > 0) & (e[:, u] < n[u] - 1) & (e[:, w] < n[w] - 1)]
        at = lambda o: number[tuple((e - o).T)]
        q = np.stack([at(step[u] + step[w]), at(step[w]), at(np.zeros(3, int)), at(step[u])], 1)
        good = (q >= 0).all(1)
        q, e = q[good], e[good]
        flip = ~inside[tuple(e.T)]
        q[flip] = q[flip][:, ::-1]
        faces.append(np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    return v, np.concatenate(faces)


def normals(v, f):
    t = v[f]
    c = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    n = np.zeros_like(v)
    for k in range(3):
        for j in range(3):
            n[:, j] += np.bincount(f[:, k], c[:, j], len(v))
    return n/np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def sheet(points, closed=False):
    """The faces of a grid of points, rows by columns; `closed` joins the last column to the first."""
    r, c = points.shape[:2]
    i = np.arange(r*c).reshape(r, c)
    j = np.roll(i, -1, 1) if closed else i[:, 1:]
    i = i if closed else i[:, :-1]
    a, b, d, e = i[:-1].ravel(), j[:-1].ravel(), j[1:].ravel(), i[1:].ravel()
    return points.reshape(-1, 3), np.concatenate([np.stack([a, b, d], 1), np.stack([a, d, e], 1)])


def tube(path, radius, sides=8):
    """A tube along points, `radius` one number or one for each; its ends are closed."""
    path = np.asarray(path, float)
    r = np.broadcast_to(np.asarray(radius, float), len(path))
    ahead = np.gradient(path, axis=0)
    ahead /= np.linalg.norm(ahead, axis=1, keepdims=True)
    side = np.zeros_like(path)
    w = np.cross(ahead[0], np.eye(3)[np.argmin(np.abs(ahead[0]))])
    for i, t in enumerate(ahead):                                               # carried along, so that it doesn't twist
        w = w - t*(w @ t)
        side[i] = w = w/np.linalg.norm(w)
    up = np.cross(side, ahead)
    a = np.arange(sides)*2*np.pi/sides
    ring = path[:, None] + r[:, None, None]*(np.cos(a)[None, :, None]*side[:, None] + np.sin(a)[None, :, None]*up[:, None])
    v, f = sheet(ring, closed=True)
    k = len(v)
    v = np.concatenate([v, path[[0, -1]]])
    i, last = np.arange(sides), (len(path) - 1)*sides
    caps = np.concatenate([np.stack([np.full(sides, k), (i + 1) % sides, i], 1), np.stack([np.full(sides, k + 1), last + i, last + (i + 1) % sides], 1)])
    f = np.concatenate([f, caps])
    return v, f[:, ::-1] if outward(v, f) < 0 else f


def outward(v, f):
    t = v[f]
    return float(np.einsum("ij,ij->", t[:, 0], np.cross(t[:, 1], t[:, 2])))


def join(*parts):
    """Several (points, faces, colours) as one."""
    v, f, c, k = [], [], [], 0
    for p in parts:
        v.append(p[0]); f.append(p[1] + k); c.append(np.broadcast_to(np.asarray(p[2], float), (len(p[0]), 3)))
        k += len(p[0])
    return np.concatenate(v), np.concatenate(f), np.concatenate(c)


def coarser(v, f, c, cell):
    """The same shape with one point for each cube of `cell` metres that it goes through."""
    _, k = np.unique(np.floor(v/cell).astype(int), axis=0, return_inverse=True)
    k = k.ravel()
    n = np.bincount(k)
    mean = lambda a: np.stack([np.bincount(k, a[:, i])/n for i in range(3)], 1)
    g = k[f]
    g = g[(g[:, 0] != g[:, 1]) & (g[:, 1] != g[:, 2]) & (g[:, 0] != g[:, 2])]
    return mean(v), np.unique(g[np.arange(len(g))[:, None], (g.argmin(1)[:, None] + np.arange(3)) % 3], axis=0), mean(np.asarray(c, float))


def hexa(text):
    return np.array([int(text[i:i + 2], 16)/255 for i in (1, 3, 5)])


def snowed(v, f, c, much=.6, scale=.09, white="#dfe8f2", low=.45):
    """Snow on what looks up."""
    n = normals(v, f)
    lie = np.clip((n[:, 2] - low)/.3 + .5*noise(v, scale, 3) - (1 - much), 0, 1)
    lie = (lie*lie*(3 - 2*lie))[:, None]
    return v, f, np.asarray(c)*(1 - lie) + hexa(white)*lie
