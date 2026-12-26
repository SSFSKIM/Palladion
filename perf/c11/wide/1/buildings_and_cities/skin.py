"""The copper of the robe cut into plates: a mesh split along lines of a number each vertex has, and each piece given a
back and a cut edge."""

import numpy as np


def split(v, f, s, iso):
    """The mesh with its triangles cut where the number `s` (a column of `v`) is `iso`."""
    d = v[:, s] - iso
    d = np.where(np.abs(d) < 1e-7, 1e-7, d)
    up = d[f] > 0
    k = up.sum(1)
    cut = (k == 1) | (k == 2)
    if not cut.any():
        return v, f
    g, u = f[cut], up[cut]
    lone = np.where(k[cut] == 1, True, False)
    first = np.argmax(u == lone[:, None], 1)
    i = np.arange(len(g))
    a, b, c = g[i, first], g[i, (first + 1) % 3], g[i, (first + 2) % 3]
    edges = np.sort(np.vstack([np.stack([a, b], 1), np.stack([a, c], 1)]), 1)
    key, back = np.unique(edges[:, 0].astype(np.int64) * len(v) + edges[:, 1], return_inverse=True)
    p, q = key // len(v), key % len(v)
    t = (d[p] / (d[p] - d[q]))[:, None]
    new = v[p] + t * (v[q] - v[p])
    back = back.reshape(-1) + len(v)
    ab, ac = back[:len(g)], back[len(g):]
    f = np.vstack([f[~cut], np.stack([a, ab, ac], 1), np.stack([ab, b, c], 1), np.stack([ab, c, ac], 1)])
    return np.vstack([v, new]), f


def side(v, f, s, iso):
    """The triangles above `iso`, and those below, of a mesh cut there."""
    up = v[f, s].mean(1) > iso
    return f[up], f[~up]


def piece(v, f):
    used, back = np.unique(f, return_inverse=True)
    return v[used], back.reshape(-1, 3)


def rim(f):
    """The edges that one triangle alone has, as it runs round them."""
    e = np.vstack([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    n = int(f.max()) + 1
    key = e[:, 0].astype(np.int64) * n + e[:, 1]
    other = e[:, 1].astype(np.int64) * n + e[:, 0]
    return e[~np.isin(key, other)]


def sheet(front, back, thick, edge):
    """A piece of the skin as a plate of copper: its face, its back `thick` behind, and the cut edge between. `front` and
    `back` are each points, triangles, outward normals and colours, the back's coarser, or None where it is never seen."""
    points, faces, normals, colours, k = [], [], [], [], 0
    if front is not None:
        p, f, n, c = front
        points, faces, normals, colours, k = [p], [f], [n], [c], len(p)
        e = rim(f)
        if len(e):
            a, b = p[e[:, 0]], p[e[:, 1]]
            out = np.cross(b - a, n[e[:, 0]])
            out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
            points.append(np.stack([a, b, b - thick * n[e[:, 1]], a - thick * n[e[:, 0]]], 1).reshape(-1, 3))
            normals.append(np.repeat(out, 4, 0))
            colours.append(np.tile(edge, (4 * len(e), 1)))
            j = k + 4 * np.arange(len(e))
            faces += [np.stack([j, j + 3, j + 2], 1), np.stack([j, j + 2, j + 1], 1)]
            k += 4 * len(e)
    if back is not None:
        p, f, n, c = back
        points.append(p - thick * n)
        normals.append(-n)
        colours.append(c)
        faces.append(f[:, ::-1] + k)
    return np.vstack(points), np.vstack(faces), np.vstack(normals), np.vstack(colours)
