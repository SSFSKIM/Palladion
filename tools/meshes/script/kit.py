"""What both things are made with: shapes as distances cast into meshes, turned and swept pieces, noise. Lengths in the thing's own, z up."""
import os
from dataclasses import dataclass

import numpy as np
from scipy.spatial import cKDTree

import palladion as P

LOOK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "look.slang")


def material(name, **fields):
    return P.ShaderMaterial(LOOK, name, **fields)


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def noise(p, cell, seed=0, octaves=4, gain=.5):
    """Clouds about 0, some -1 to 1, at places p (..., 3); `cell` is the size of the largest, one number or three."""
    table = np.random.default_rng(seed).uniform(-1, 1, (32, 32, 32)).astype(np.float32)
    p, out, total = np.asarray(p, np.float32) / np.asarray(cell, np.float32), 0, 0
    for k in range(octaves):
        q = p * 2**k + 7.3 * k
        i = np.floor(q)
        f = q - i
        f = f * f * f * (f * (f * 6 - 15) + 10)
        i = i.astype(int)
        sum_ = 0
        for c in range(8):
            o = np.array([c & 1, c >> 1 & 1, c >> 2 & 1])
            w = np.where(o == 1, f, 1 - f).prod(-1)
            j = (i + o) & 31
            sum_ = sum_ + w * table[j[..., 0], j[..., 1], j[..., 2]]
        out, total = out + gain**k * sum_, total + gain**k
    return np.clip(out / total * 1.6, -1, 1)


# ---- pieces -----------------------------------------------------------------------------------------------------------

@dataclass
class Piece:
    """A mesh in the making: places, triangles, normals, and two numbers a place for the material (how deep it lies, how much of an edge it is)."""
    v: np.ndarray
    f: np.ndarray
    n: np.ndarray
    uv: np.ndarray

    def at(self, place, axis=(0, 0, 1), up=(0, 0, 1), spin=0.0, size=1.0):
        """Its own z laid along `axis`, its y as near to `up` as that leaves, turned by `spin` about the axis."""
        a = np.asarray(axis, float) / np.linalg.norm(axis)
        u = np.asarray(up, float)
        u = u - a * (a @ u)
        u = np.array([0, -1., 0]) - a * -a[1] if np.linalg.norm(u) < 1e-6 else u
        u /= np.linalg.norm(u)
        x = np.cross(u, a)
        c, s = np.cos(spin), np.sin(spin)
        m = np.stack([c * x + s * u, c * u - s * x, a])
        return Piece(self.v * size @ m + np.asarray(place, float), self.f, self.n @ m, self.uv)

    def mirrored(self, axis=0):
        s = np.ones(3)
        s[axis] = -1
        return Piece(self.v * s, self.f[:, ::-1], self.n * s, self.uv)

    def __add__(self, other):
        return merged([self, other])


def drawn(piece, look, **more):
    return P.Mesh(piece.v, piece.f, normals=piece.n, uvs=piece.uv, material=look, **more)


def merged(pieces):
    pieces = list(pieces)
    first = np.cumsum([0] + [len(p.v) for p in pieces])
    return Piece(np.concatenate([p.v for p in pieces]), np.concatenate([p.f + k for p, k in zip(pieces, first)]),
                 np.concatenate([p.n for p in pieces]), np.concatenate([p.uv for p in pieces]))


def normals(v, f):
    """Smooth ones, by the triangles' areas."""
    face = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    n = np.stack([sum(np.bincount(f[:, c], face[:, k], len(v)) for c in range(3)) for k in range(3)], -1)
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-20)


def sheet(p, close=(False, False), uv=None, flip=False, n=None):
    """A mesh through a grid of places (m, n, 3), closed along either way or not."""
    m, k = p.shape[:2]
    i, j = (g.ravel() for g in np.meshgrid(np.arange(m - (not close[0])), np.arange(k - (not close[1])), indexing="ij"))
    a, b, c, d = i * k + j, (i + 1) % m * k + j, (i + 1) % m * k + (j + 1) % k, i * k + (j + 1) % k
    f = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)])
    f = f[:, ::-1] if flip else f
    v = np.asarray(p, float).reshape(-1, 3)
    return Piece(v, f, normals(v, f) if n is None else n.reshape(-1, 3), np.zeros((len(v), 2)) if uv is None else np.asarray(uv, float).reshape(-1, 2))


def clipped(piece, level):
    """What of it lies where `level`, a number a place, is above 0; the edge is cut through the triangles."""
    v, f, n, uv = piece.v, piece.f, piece.n, piece.uv
    inside = level > 0
    count = inside[f].sum(1)
    out, more, extra, at = [f[count == 3]], [], {}, len(v)
    ends = []

    def cut(a, b):
        nonlocal at
        key = np.sort(np.stack([a, b], 1), 1)
        ends.append(key)
        at += len(key)
        return np.arange(at - len(key), at)
    for c in (1, 2):
        g = f[count == c]
        if not len(g):
            continue
        lone = inside[g] if c == 1 else ~inside[g]
        k = lone.argmax(1)
        a, b, d = (g[np.arange(len(g)), (k + s) % 3] for s in range(3))
        ab, ad = cut(a, b), cut(a, d)
        out += [np.stack([a, ab, ad], 1)] if c == 1 else [np.stack([ab, b, d], 1), np.stack([ab, d, ad], 1)]
    if ends:
        e = np.concatenate(ends)
        t = (level[e[:, 0]] / (level[e[:, 0]] - level[e[:, 1]]))[:, None]
        v, n, uv = (np.concatenate([w, w[e[:, 0]] * (1 - t) + w[e[:, 1]] * t]) for w in (v, n, uv))
    f = np.concatenate(out)
    used, f = np.unique(f, return_inverse=True)
    return Piece(v[used], f.reshape(-1, 3), n[used], uv[used])


def sweep(path, radius, sides=16, close=False, uv=(0, 0), flat=1.0):
    """A round bar along places (n, 3); `radius` is one number or one a place."""
    p = np.asarray(path, float)
    t = np.roll(p, -1, 0) - np.roll(p, 1, 0) if close else np.gradient(p, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    side = np.cross(t[0], [0, 0, 1.] if abs(t[0][2]) < .9 else [1., 0, 0])
    frame = []
    for k in range(len(p)):  # carried along, so that it does not twist
        side = side - t[k] * (side @ t[k])
        side /= np.linalg.norm(side)
        frame.append(side)
    s = np.array(frame)
    b = np.cross(t, s)
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    r = np.broadcast_to(np.asarray(radius, float), len(p))[:, None, None]
    ring = np.cos(a)[None, :, None] * s[:, None] + flat * np.sin(a)[None, :, None] * b[:, None]
    out = sheet(p[:, None] + r * ring, (close, True), np.broadcast_to(np.asarray(uv, float), (len(p), sides, 2)))
    if close:
        return out
    caps = [Piece(np.concatenate([out.v[k * sides:(k + 1) * sides], p[k][None]]), np.array([(i, (i + 1) % sides, sides)[::w] for i in range(sides)]),
                  np.tile(t[k] * w, (sides + 1, 1)), np.tile(np.asarray(uv, float), (sides + 1, 1))) for k, w in ((0, -1), (len(p) - 1, 1))]
    return merged([facing_out(out), *caps])


def facing_out(piece):
    v, f = piece.v, piece.f
    wrong = np.einsum("ij,ij->", v[f[:, 0]] - v.mean(0), np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])) < 0
    return Piece(v, f[:, ::-1], -piece.n, piece.uv) if wrong else piece


def curve(points, n=60, close=False):
    """A smooth way through places (Catmull and Rom)."""
    p = np.asarray(points, float)
    q = np.concatenate([p[-1:], p, p[:2]]) if close else np.concatenate([2 * p[:1] - p[1:2], p, 2 * p[-1:] - p[-2:-1]])
    t = np.linspace(0, len(p) - (not close), n, endpoint=not close)
    i = np.minimum(t.astype(int), len(q) - 4)
    u = (t - i)[:, None]
    a, b, c, d = q[i], q[i + 1], q[i + 2], q[i + 3]
    return .5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u**2 + (3 * b - a - 3 * c + d) * u**3)


def turned(outline, sides=240, soft=0.0, fine=.002):
    """An outline of (distance from z, height) turned about z."""
    q = np.array(outline, float)
    if soft:  # its corners cut twice
        for _ in range(3):
            a, b = q[:-1], q[1:]
            long = np.linalg.norm(b - a, axis=1, keepdims=True)
            w = np.minimum(soft / np.maximum(long, 1e-9), .25)
            q = np.concatenate([q[:1], np.stack([a + (b - a) * w, b - (b - a) * w], 1).reshape(-1, 2)[1:-1], q[-1:]])
            soft *= .5
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    p = np.stack([np.cos(a)[:, None] * q[:, 0], np.sin(a)[:, None] * q[:, 0], np.broadcast_to(q[:, 1], (sides, len(q)))], -1)
    return sheet(p, (True, False))


# ---- shapes as distances: each takes places (..., 3) and gives how far outside they lie --------------------------------

def join(a, b, k=0.0):
    """Both, with a fillet of about k."""
    if not k:
        return np.minimum(a, b)
    h = np.maximum(k - np.abs(a - b), 0) / k
    return np.minimum(a, b) - h * h * h * k / 6


def cut(a, b, k=0.0):
    """a without b."""
    return -join(-a, b, k)


def common(a, b, k=0.0):
    return -join(-a, -b, k)


def away(p, c):
    return p - np.asarray(c, np.float32)


def ball(p, c, r):
    return np.linalg.norm(away(p, c), axis=-1) - r


def egg(p, c, r):
    r = np.asarray(r, np.float32)
    q = away(p, c)
    a, b = np.linalg.norm(q / r, axis=-1), np.linalg.norm(q / (r * r), axis=-1)
    return a * (a - 1) / np.maximum(b, 1e-6)


def bar(p, a, b, r0, r1=None):
    """Round from a to b, thinner at one end if asked."""
    a, b = np.asarray(a, np.float32), np.asarray(b, np.float32)
    d = b - a
    t = np.clip((p - a) @ d / (d @ d), 0, 1)
    return np.linalg.norm(p - a - t[..., None] * d, axis=-1) - (r0 if r1 is None else r0 + (r1 - r0) * t)


def disc(p, r, z0, z1, round=.001, c=(0, 0)):  # noqa: A002
    """A cylinder on z, its edges rounded."""
    a = np.hypot(p[..., 0] - c[0], p[..., 1] - c[1]) - r + round
    b = np.abs(p[..., 2] - (z0 + z1) / 2) - (z1 - z0) / 2 + round
    return np.minimum(np.maximum(a, b), 0) + np.hypot(np.maximum(a, 0), np.maximum(b, 0)) - round


def ring(p, r0, r1, z0, z1, round=.001):  # noqa: A002
    a = np.abs(np.hypot(p[..., 0], p[..., 1]) - (r0 + r1) / 2) - (r1 - r0) / 2 + round
    b = np.abs(p[..., 2] - (z0 + z1) / 2) - (z1 - z0) / 2 + round
    return np.minimum(np.maximum(a, b), 0) + np.hypot(np.maximum(a, 0), np.maximum(b, 0)) - round


def box(p, c, half, round=.001):  # noqa: A002
    q = np.abs(away(p, c)) - np.asarray(half, np.float32) + round
    return np.minimum(q.max(-1), 0) + np.linalg.norm(np.maximum(q, 0), axis=-1) - round


def hexagon(p, r, z0, z1, round=.001):  # noqa: A002
    q = np.abs(p)
    a = np.maximum(q[..., 0] * .8660254 + q[..., 1] * .5, q[..., 1]) - r + round
    b = np.abs(p[..., 2] - (z0 + z1) / 2) - (z1 - z0) / 2 + round
    return np.minimum(np.maximum(a, b), 0) + np.hypot(np.maximum(a, 0), np.maximum(b, 0)) - round


def slope(shape, v, h=4e-4):
    e = np.eye(3) * h
    g = np.stack([shape(v + e[k]) - shape(v - e[k]) for k in range(3)], -1)
    return g / np.maximum(np.linalg.norm(g, axis=-1, keepdims=True), 1e-12)


def cast(shape, low, high, step, deep=.006, bump=None):
    """The surface of a shape as a mesh, by surface nets: one place in each cell that the surface crosses, then drawn onto it."""
    low = np.asarray(low, float)
    n = np.ceil((np.asarray(high, float) - low) / step).astype(int) + 1
    axes = [(low[k] + step * np.arange(n[k])).astype(np.float32) for k in range(3)]
    d = np.concatenate([shape(np.stack(np.meshgrid(xs, axes[1], axes[2], indexing="ij"), -1)) for xs in np.array_split(axes[0], max(1, n.prod() // 1500000 + 1))])
    s = d < 0
    corners = [np.array([c & 1, c >> 1 & 1, c >> 2 & 1]) for c in range(8)]
    part = lambda a, o: a[o[0]:a.shape[0] - 1 + o[0], o[1]:a.shape[1] - 1 + o[1], o[2]:a.shape[2] - 1 + o[2]]  # noqa: E731
    count = sum(part(s, o).astype(np.int8) for o in corners)
    cells = np.argwhere((count > 0) & (count < 8))
    number = np.full(count.shape, -1)
    number[tuple(cells.T)] = np.arange(len(cells))
    where, weight = np.zeros((len(cells), 3)), np.zeros(len(cells))
    for a in range(8):
        for k in range(3):
            if a >> k & 1:
                continue
            i, j = cells + corners[a], cells + corners[a | 1 << k]
            u, w = d[tuple(i.T)], d[tuple(j.T)]
            hit = (u < 0) != (w < 0)
            t = np.where(hit, u / np.where(hit, u - w, 1), 0)
            place = corners[a] + t[:, None] * np.eye(3)[k]
            where += place * hit[:, None]
            weight += hit
    v = low + step * (cells + where / weight[:, None])
    quads = []
    for k in range(3):
        a, b = (k + 1) % 3, (k + 2) % 3
        u, w = np.take(s, range(n[k] - 1), k), np.take(s, range(1, n[k]), k)
        e = np.argwhere(u != w)
        e = e[(e[:, a] > 0) & (e[:, b] > 0) & (e[:, a] < n[a] - 1) & (e[:, b] < n[b] - 1)]
        inward = u[tuple(e.T)]
        da, db = np.eye(3, dtype=int)[a], np.eye(3, dtype=int)[b]
        q = np.stack([number[tuple((e - x).T)] for x in (da + db, db, 0 * da, da)], 1)
        quads.append(np.where(inward[:, None], q, q[:, ::-1]))
    q = np.concatenate(quads)
    f = np.concatenate([q[:, :3], q[:, [0, 2, 3]]])
    for _ in range(2):
        v = v - slope(shape, v) * np.clip(shape(v), -step, step)[:, None]
    m = slope(shape, v)
    cave = 1 - np.clip(shape(v + m * deep) / deep, 0, 1)
    edge = np.clip(1 + shape(v - m * deep * .5) / (deep * .5), 0, 1)
    if bump is not None:
        v = v + m * bump(v, m)[:, None]
        m = normals(v, f)
    return Piece(v, f, m, np.stack([cave, edge], 1))


def near(piece, others, reach):
    """1 where a place of it touches one of the others, falling to 0 at `reach`."""
    d, _ = cKDTree(np.concatenate([o.v for o in others])).query(piece.v, distance_upper_bound=reach)
    return 1 - np.minimum(d / reach, 1)


def hairs(roots, ways, radius, shade, bend=5, sides=4):
    """Hairs as one mesh: `roots` (n, 3), `ways` (n, bend, 3) from the root, thin at the end; `shade` a number each."""
    n = len(roots)
    p = roots[:, None] + ways
    t = np.gradient(p, axis=1)
    t /= np.maximum(np.linalg.norm(t, axis=-1, keepdims=True), 1e-9)
    s = np.cross(t, [.3, .2, 1.])
    s /= np.maximum(np.linalg.norm(s, axis=-1, keepdims=True), 1e-9)
    b = np.cross(t, s)
    a = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    k = p.shape[1]
    r = np.asarray(radius) * np.sqrt(np.linspace(1, .04, k))
    o = np.cos(a)[None, None, :, None] * s[:, :, None] + np.sin(a)[None, None, :, None] * b[:, :, None]
    v = p[:, :, None] + r[None, :, None, None] * o
    i, j, h = (g.ravel() for g in np.meshgrid(np.arange(n), np.arange(k - 1), np.arange(sides), indexing="ij"))
    at = lambda j, h: (i * k + j) * sides + h % sides  # noqa: E731
    q = np.stack([at(j, h), at(j, h + 1), at(j + 1, h + 1), at(j + 1, h)], 1)
    uv = np.stack([np.broadcast_to(np.asarray(shade)[:, None, None], v.shape[:3]), np.broadcast_to(np.linspace(0, 1, k)[None, :, None], v.shape[:3])], -1)
    return Piece(v.reshape(-1, 3), np.concatenate([q[:, :3], q[:, [0, 2, 3]]]), o.reshape(-1, 3), uv.reshape(-1, 2))
