"""Shapes made of blended ellipsoids (a distance field), their skins, and places on them for fur."""
import numpy as np


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def smin(a, b, k):
    h = np.clip(.5 + .5 * (b - a) / k, 0, 1)
    return b * (1 - h) + a * h - k * h * (1 - h)


class Blob:
    """Ellipsoids ((x, y, z), (rx, ry, rz), k) that melt into one another, each over a width k."""

    def __init__(self, *parts):
        self.parts = [(np.array(c, float), np.array(r, float), k) for c, r, k in parts]

    def __call__(self, p):
        d = None
        for c, r, k in self.parts:
            q = (p - c) / r
            n = np.linalg.norm(q, axis=-1)
            g = np.linalg.norm(q / r, axis=-1)
            e = n * (n - 1) / np.maximum(g, 1e-6)
            d = e if d is None else smin(e, d, k)
        return d

    def normal(self, p, h=2e-3):
        e = np.eye(3) * h
        return unit(np.stack([self(p + e[i]) - self(p - e[i]) for i in range(3)], -1))

    def cast(self, origin, ways, far):
        """Where rays from inside leave the body for the last time."""
        lo, hi = np.zeros(len(ways)), np.full(len(ways), far)
        for _ in range(40):
            mid = .5 * (lo + hi)
            inside = self(origin + ways * mid[:, None]) < 0
            lo, hi = np.where(inside, mid, lo), np.where(inside, hi, mid)
        return origin + ways * hi[:, None]

    def skin(self, origin, far, n=96, m=160):
        """A closed grid of triangles over it, seen from `origin`."""
        t = np.linspace(0, np.pi, n + 1)
        a = np.arange(m) * 2 * np.pi / m
        T, A = np.meshgrid(t, a, indexing="ij")
        w = np.stack([np.sin(T) * np.cos(A), np.sin(T) * np.sin(A), np.cos(T)], -1).reshape(-1, 3)
        v = self.cast(np.array(origin, float), w, far)
        i, j = np.meshgrid(np.arange(n), np.arange(m), indexing="ij")
        i, j = i.ravel(), j.ravel()
        p, q, r, s = i * m + j, (i + 1) * m + j, (i + 1) * m + (j + 1) % m, i * m + (j + 1) % m
        f = np.concatenate([np.stack([p, q, r], -1), np.stack([p, r, s], -1)])
        area = np.linalg.norm(np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]]), axis=1)
        return v, f[area > 1e-9]


def scatter(v, f, count, rng, weight=None):
    """`count` places on triangles, evenly by area (times `weight` of a place)."""
    a = np.linalg.norm(np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]]), axis=1)
    if weight is not None:
        a = a * weight(v[f].mean(1))
    t = f[rng.choice(len(f), count, p=a / a.sum())]
    u, w = rng.random((2, count, 1))
    flip = u + w > 1
    u, w = np.where(flip, 1 - u, u), np.where(flip, 1 - w, w)
    return v[t[:, 0]] * (1 - u - w) + v[t[:, 1]] * u + v[t[:, 2]] * w


def strand(path, width, normal, sides=3):
    """A thin tapered tube along `path` (k x 3), its radius `width` at each point; all its normals lean to `normal`."""
    path = np.asarray(path, float)
    k = len(path)
    d = unit(np.gradient(path, axis=0))
    side = unit(np.cross(d, [0, 0, 1.]) + 1e-6)
    up = np.cross(side, d)
    v, n = [], []
    for i in range(k):
        for s in range(sides):
            a = 2 * np.pi * s / sides + .5
            o = side[i] * np.cos(a) + up[i] * np.sin(a)
            v.append(path[i] + o * width[i])
            n.append(unit(.35 * o + np.asarray(normal, float)))
    f = [(i * sides + s, i * sides + (s + 1) % sides, (i + 1) * sides + (s + 1) % sides, (i + 1) * sides + s)
         for i in range(k - 1) for s in range(sides)]
    f = np.array([t for a, b, c, e in f for t in ((a, b, c), (a, c, e))])
    v, n = np.array(v), np.array(n)
    out = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    away = v[f].mean(1) - np.repeat(.5 * (path[:-1] + path[1:]), 2 * sides, axis=0)
    return v, f if (out * away).sum() > 0 else f[:, ::-1], n


def joined(parts):
    v, f, n, at = [], [], [], 0
    for a, b, c in parts:
        v.append(a), f.append(b + at), n.append(c)
        at += len(a)
    return np.concatenate(v), np.concatenate(f), np.concatenate(n)


def tuft(rng, hairs=7, spread=.16, bend=.55, points=5, thick=.022, sides=3):
    """A lock one unit long: hairs that leave the skin along +z and bend over towards +x. Its normals are nearly the skin's."""
    parts = []
    for _ in range(hairs):
        a, r = rng.uniform(0, 2 * np.pi), spread * np.sqrt(rng.random())
        root = np.array([r * np.cos(a), r * np.sin(a), 0])
        long, b, y = rng.uniform(.72, 1.05), bend * rng.uniform(.75, 1.25), rng.normal(0, .12)
        t = np.linspace(0, 1, points)
        lean = b * 1.45 * t ** 1.0
        x = np.concatenate([[0], np.cumsum(np.sin(lean[1:]) * long / (points - 1))])
        z = np.concatenate([[0], np.cumsum(np.cos(lean[1:]) * long / (points - 1))])
        tip = np.stack([x, y * t ** 1.5 - root[1] * .5 * t, z], -1) + root * [1, 1, 0]
        parts.append(strand(tip, thick * (1 - t ** 1.6 * .93), (-.12, 0, .55), sides))
    return joined(parts)
