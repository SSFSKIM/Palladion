"""The skin of a thing, for a hand that closes on it: how far places are from it, less than 0 inside, whatever solids, sheets and threads it is of.

Its triangles near the hand are cut small, and a place is as far from the thing as from the nearest of them. What is closed has an inside, each body
of it by itself, so that a cup with its handle, or dough with its icing, is all of them; a sheet of paper has none."""

from __future__ import annotations

import copy
import math

import numpy as np

#: The cells of a field each way, the pieces at most that a skin is cut into, and its corners that count as one, by its size.
CELLS, MOST, SAME = 44, 30000, 1e-5


def _cut(tris, middle, reach, fine):
    """The triangles near a place, cut until none is longer than `fine`, or, where that would be too many, a little more than that."""
    def near(t):
        c = t.mean(1)
        far = np.linalg.norm(t - c[:, None], axis=2).max(1)
        here = np.linalg.norm(c - middle, axis=1) - far <= reach
        return t[here], far[here]

    tris, far = near(tris)
    most = max(4 * MOST, 2 * len(tris))
    while True:
        out, t, f, count = [], tris, far, 0
        while len(t):
            out.append(t[f <= .6 * fine])
            count += len(out[-1])
            a, b, c = t[f > .6 * fine].transpose(1, 0, 2)
            if len(a) and count + 4 * len(a) > most:
                break
            ab, bc, ca = (a + b) / 2, (b + c) / 2, (c + a) / 2
            t, f = near(np.concatenate([np.stack(k, 1) for k in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca))]))
        else:
            return np.concatenate(out) if out else np.zeros((0, 3, 3))
        fine *= 1.6


def _as_one(rows) -> np.ndarray:
    """Each row of small whole numbers as one number, in the same order: `np.unique` of those is some ten times as fast."""
    rows = rows - rows.min(0) if len(rows) else rows
    out = np.zeros(len(rows), np.int64)
    for k in range(rows.shape[1]):
        out = out * (int(rows[:, k].max()) + 1 if len(rows) else 1) + rows[:, k]
    return out


def _bodies(tris) -> list:
    """The triangles by the bodies they are of, those that share corners, and whether each is closed: `[(triangles, closed)]`, the open ones as one. A closed
    one's go round the way that has its inside inside, whatever mirrors it is seen through."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    size = max(float(np.ptp(tris.reshape(-1, 3), 0).max()), 1e-12)
    _, one = np.unique(_as_one(np.round(tris.reshape(-1, 3) / (SAME * size)).astype(np.int64)), return_inverse=True)
    f = one.reshape(-1, 3)
    good = (f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 2] != f[:, 0])
    f, tris, n = f[good], tris[good], int(one.max()) + 1
    edges = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    _, body = connected_components(coo_matrix((np.ones(len(edges)), edges.T), (n, n)), directed=False)
    body = body[f[:, 0]]
    _, which, many = np.unique(_as_one(np.sort(edges, 1)), return_inverse=True, return_counts=True)
    alone = np.bincount(np.tile(body, 3), (many[which.ravel()] < 2).astype(float), body.max() + 1 if len(body) else 0)
    all_ = np.bincount(body, minlength=len(alone))
    closed = alone <= .02 * all_
    out = []
    for k in np.nonzero(closed & (all_ > 0))[0]:
        t = tris[body == k]
        a, b, c = (t - t.reshape(-1, 3).mean(0)).transpose(1, 0, 2)
        out.append((t if (a * np.cross(b, c)).sum() >= 0 else t[:, ::-1], True))
    if len(out) > 40:  # crumbs on it: the smallest are only there
        out.sort(key=lambda b: -np.ptp(b[0].reshape(-1, 3), 0).max())
        out, crumbs = out[:40], [b[0] for b in out[40:]]
    else:
        crumbs = []
    if len(rest := [*crumbs, *([tris[~closed[body]]] if (~closed[body]).any() else [])]):
        out.append((np.concatenate(rest), False))
    return out


def capped(tris) -> np.ndarray:
    """What is cut out of a larger skin, a hand of its body, with a lid on each of its openings: so it has an inside, as the whole has."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    if not len(tris):
        return tris
    size = max(float(np.ptp(tris.reshape(-1, 3), 0).max()), 1e-12)
    _, first, one = np.unique(_as_one(np.round(tris.reshape(-1, 3) / (SAME * size)).astype(np.int64)), return_index=True, return_inverse=True)
    f, at, n = one.reshape(-1, 3), tris.reshape(-1, 3)[first], len(first)
    f = f[(f[:, 0] != f[:, 1]) & (f[:, 1] != f[:, 2]) & (f[:, 2] != f[:, 0])]
    edges = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]])
    _, which, many = np.unique(_as_one(np.sort(edges, 1)), return_inverse=True, return_counts=True)
    rim = edges[many[which.ravel()] < 2]
    if not len(rim):
        return tris
    _, loop = connected_components(coo_matrix((np.ones(len(rim)), rim.T), (n, n)), directed=False)
    k = loop[rim[:, 0]]
    much = np.maximum(np.bincount(k, minlength=loop.max() + 1), 1)[:, None]
    middle = np.stack([np.bincount(k, at[rim].mean(1)[:, i], loop.max() + 1) for i in range(3)], 1) / much
    return np.concatenate([tris, np.stack([at[rim[:, 1]], at[rim[:, 0]], middle[k]], 1)])


def _round(tris) -> list:
    """The tightest skin without hollows about a body, as the ways out of its sides and how far those are: one, or none about what is flat."""
    from scipy.spatial import ConvexHull, QhullError

    try:
        sides = ConvexHull(tris.reshape(-1, 3)).equations
    except QhullError:
        return []
    return [(sides[:, :3], sides[:, 3])]


def _far(t, closed: bool, places, seen_from) -> np.ndarray:
    """How far places are from one body, less than 0 inside of it."""
    from scipy.spatial import cKDTree

    c, n = t.mean(1), np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    n = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-18)
    d, i = cKDTree(c).query(places, k=min(4, len(c)), workers=-1)
    d, i = d.reshape(len(places), -1), i.reshape(len(places), -1)
    off = places[:, None] - c[i]
    up = (off * n[i]).sum(-1)
    flat = np.sqrt(np.maximum((off * off).sum(-1) - up * up, 0.0))
    much = np.linalg.norm(t[i[:, 0]] - c[i[:, 0], None], axis=2).max(1)  # over a piece itself a place is as far as from its plane
    d = np.sqrt(up[:, 0] ** 2 + np.maximum(flat[:, 0] - .7 * much, 0.0) ** 2)
    if closed:
        return np.where((up / ((off * off).sum(-1) + 1e-18)).sum(1) < 0, -d, d)
    if seen_from is not None:
        return np.where(up[:, 0] * ((np.asarray(seen_from, float) - c[i[:, 0]]) * n[i[:, 0]]).sum(1) < 0, -d, d)
    return d


class Field:
    """How far places are from a skin of `triangles` (n x 3 x 3), within `reach` of a `middle`: an array of places gives one of numbers. `seen_from`: a sheet,
    the ground, is solid beyond its side that this place is on."""

    def __init__(self, triangles, middle, reach: float, seen_from=None):
        tris, middle = np.asarray(triangles, float), np.asarray(middle, float)
        low, high = np.maximum(tris.reshape(-1, 3).min(0), middle - reach), np.minimum(tris.reshape(-1, 3).max(0), middle + reach)
        size = float(np.linalg.norm(np.maximum(high - low, 0))) if (high >= low).all() else 0.0
        fine = max(size / 40, 1e-9)
        bodies = _bodies(tris)
        self.round = [h for t, closed in bodies if closed and len(t) > 3 and np.ptp(t.reshape(-1, 3), 0).max() < 2 * reach for h in _round(t)]
        bits = [(_cut(t, middle, 1.8 * reach, fine), closed) for t, closed in bodies]
        bits = [(t, closed) for t, closed in bits if len(t)]
        self.tris = tris[np.linalg.norm(np.clip(middle, tris.min(1), tris.max(1)) - middle, axis=1) <= reach]
        self.near = np.concatenate([t.mean(1) for t, _ in bits]) if bits else np.zeros((0, 3))
        self.much = np.concatenate([np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1) / 2 for t, _ in bits]) if bits else np.zeros(0)  # how large each of those is
        if not bits:
            return
        here = self.near[np.linalg.norm(self.near - middle, axis=1) <= 1.8 * reach]
        self.middle = here.mean(0)
        _, _, V = np.linalg.svd(here - self.middle, full_matrices=False)  # along its own ways, so that a thin rod has as many cells across
        self.ways = V.T if np.linalg.det(V) > 0 else V.T * (1, 1, -1)
        at = (here - self.middle) @ self.ways
        self.low, self.high = at.min(0), at.max(0)
        more = np.minimum(np.maximum(.25 * (self.high - self.low), .06 * reach), .2 * reach)
        self.low, self.high = self.low - more, self.high + more
        self.step = (self.high - self.low) / (CELLS - 1)
        grid = np.stack(np.meshgrid(*(np.linspace(a, b, CELLS) for a, b in zip(self.low, self.high)), indexing="ij"), -1).reshape(-1, 3) @ self.ways.T + self.middle
        best = np.full(len(grid), np.inf)
        for t, closed in sorted(bits, key=lambda b: -np.ptp(b[0].reshape(-1, 3), 0).max()):  # the largest first: most of the others are only near for a few cells
            p = t.reshape(-1, 3)
            away = (np.maximum(np.maximum(p.min(0) - grid, grid - p.max(0)), 0.0) ** 2).sum(1)
            some = np.nonzero((away < best * np.abs(best)) | (away == 0))[0] if np.isfinite(best[0]) and (closed or seen_from is None) else np.arange(len(grid))  # in a box it may be deeper in this body than in another
            if len(some):
                best[some] = np.minimum(best[some], _far(t, closed, grid[some], seen_from))
        self.values = best.reshape(CELLS, CELLS, CELLS)

    def __call__(self, places):
        from scipy.ndimage import map_coordinates

        p = (np.asarray(places, float) - self.middle) @ self.ways
        q = np.clip(p, self.low, self.high)
        at = map_coordinates(self.values, ((q - self.low) / self.step).reshape(-1, 3).T, order=1, mode="nearest").reshape(p.shape[:-1])
        p -= q
        return at + np.sqrt((p * p).sum(-1))

    def turned(self, R) -> "Field":
        """The same for places that are told in other ways, `p @ R`."""
        out = copy.copy(self)
        out.near, out.middle, out.ways, out.tris = self.near @ R, self.middle @ R, R.T @ self.ways, self.tris @ R
        out.round = [(n @ R, d) for n, d in self.round]
        return out

    def through(self, a, b) -> np.ndarray:
        """Whether each way straight from a place to another goes through a skin: what is thinner than a finger has no inside to be found in."""
        t = self.tris
        u, v, d = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0], (b - a)[:, None]
        h = np.cross(d, v)
        flat = (u * h).sum(-1)
        f = 1 / np.where(np.abs(flat) < 1e-18, np.inf, flat)
        s = a[:, None] - t[:, 0]
        q = np.cross(s, u)
        x, y, z = f * (s * h).sum(-1), f * (d * q).sum(-1), f * (v * q).sum(-1)
        return ((np.abs(flat) >= 1e-18) & (x >= 0) & (y >= 0) & (x + y <= 1) & (z > 0) & (z < 1)).any(1)

    def within(self, places) -> np.ndarray:
        """How deep places are in the room that its bodies have round them, a ring's hole, a cup's hollow; less than 0 out of that."""
        return np.max([-(places @ n.T + d).max(-1) for n, d in self.round], 0) if self.round else np.full(places.shape[:-1], -np.inf)

    def out(self, places, by: float):
        """The way straight out of it at places, by how far it is a little to each side."""
        d = np.stack([self(places + e) - self(places - e) for e in by * np.eye(3)], -1)
        return d / np.maximum(np.linalg.norm(d, axis=-1, keepdims=True), 1e-12)


def weight(tris) -> tuple:
    """Where the weight of what has this skin is: of all that its closed bodies hold, or of its sheets, by how large they are; and how much room they hold."""
    whole, much = np.zeros(3), 0.0
    bodies = _bodies(tris)
    for t, closed in bodies if any(c for _, c in bodies) else [(t, False) for t, _ in bodies]:
        n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
        m = t.reshape(-1, 3).mean(0)
        v = ((t[:, 0] - m) * n).sum(1) / 6 if closed else np.linalg.norm(n, axis=1) / 2 * (0.0 if any(c for _, c in bodies) else 1.0)
        at = (t.sum(1) + m) / 4 if closed else t.mean(1)
        whole, much = whole + (v[:, None] * at).sum(0), much + float(v.sum())
    return whole / much if much > 1e-18 else np.asarray(tris).reshape(-1, 3).mean(0), much if any(c for _, c in bodies) else 0.0


def side_of(tris, at) -> np.ndarray | None:
    """Which way the flat side of a thing looks that a place is on, a hammer's face, a book's cover; None where it is on none: on an edge, a point or a round."""
    size = float(np.ptp(tris.reshape(-1, 3), 0).max())
    r = .04 * size
    t = tris[((tris.min(1) < at + r) & (tris.max(1) > at - r)).all(1)]
    t = _cut(t, at, r, r / 2) if len(t) else t
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    much = np.linalg.norm(n, axis=1)
    near = (np.linalg.norm(t.mean(1) - at, axis=1) < r) & (much > 0)
    if much[near].sum() < np.pi * r * r:  # `much` is twice the area: less than half of what is round it
        return None
    n, much = n[near], much[near]
    out = n[(much * np.linalg.norm(t[near].mean(1) - at, axis=1).max() - much * np.linalg.norm(t[near].mean(1) - at, axis=1)).argmax()]
    out = out / np.linalg.norm(out)
    flat = abs(n @ out) > .98 * much  # whichever way round its triangles go
    if much[~flat].sum() > .1 * much.sum() or abs((t[near].mean(1) - at) @ out).max() > .15 * r:
        return None
    return out


def round_about(tris, at, way) -> float:
    """How much the look of what has this skin changes as it is rolled about a line through `at` along `way`: 0 for a pen about its own, 1 where that is a quarter of its size and more."""
    p = np.asarray(tris, float).mean(1) - at
    p = p[np.linspace(0, len(p) - 1, min(len(p), 600)).astype(int)]
    size, worst = float(np.linalg.norm(p, axis=1).max()), 0.0
    for a in (.5 * np.pi, .8 * np.pi):
        c, s, k = np.cos(a), np.sin(a), np.asarray(way, float) / np.linalg.norm(way)
        q = p * c + np.cross(k, p) * s + (p @ k)[:, None] * k * (1 - c)
        worst = max(worst, float(np.linalg.norm(q[:, None] - p[None], axis=-1).min(1).mean()))
    return min(worst / max(.12 * size, 1e-12), 1.0)


def rim_round(tris, at, many: int = 8) -> np.ndarray:
    """Places of a round edge or wall that `at` is on, `many` x 3, itself the first and the others evenly round from it: of a cup's rim, wherever that has its handle. It alone where that is not round, or no wider than a tenth of the thing."""
    tris, at = np.asarray(tris, float), np.asarray(at, float)
    P = tris.reshape(-1, 3)
    size, middle = float(np.ptp(P, 0).max()), weight(tris)[0]
    for n in np.eye(3)[[2, 0, 1]]:  # upright as it lies by itself, or along another of its own ways
        level = (at - middle) @ n
        off = (tris - at) @ n + .02 * size * np.sign(level)  # cut a little on this side of an edge
        crossed = (off.min(1) < 0) & (off.max(1) > 0)
        if not crossed.any():
            continue
        ends = _cut_by(tris[crossed], off[crossed])
        long = np.linalg.norm(ends[:, 1] - ends[:, 0], axis=1)
        if not long.sum() > .3 * size:
            continue
        x = np.linalg.svd(n[None])[2][1:]  # two ways across
        q, w = ((ends[:, :1] + (ends[:, 1:] - ends[:, :1]) * np.linspace(.05, .95, 7)[None, :, None]) @ x.T).reshape(-1, 2), np.repeat(long, 7)
        if (c := _middle_of(q, w, at @ x.T)) is None or not np.linalg.norm(r := at - (c @ x + (at @ n) * n)) > .1 * size:
            continue
        a = np.linspace(0, 2 * np.pi, many, endpoint=False)[:, None]
        round_ = at - r + r * np.cos(a) + np.cross(n, r) * np.sin(a)
        lines = ends[:, [0, 1, 1]]
        if all(np.linalg.norm(nearest(of, p) - p, axis=1).min() < much * size for p in round_ for of, much in ((tris, .02), (lines, .04))):
            return round_
    return at[None]


def _cut_by(tris, d) -> np.ndarray:
    """The lines, n x 2 x 3, in which triangles cross the plane from which their corners are `d` off, on both sides of it."""
    alone = np.where((d > 0).sum(1) == 1, (d > 0).argmax(1), (d <= 0).argmax(1))  # the corner that is by itself on its side
    i = np.arange(len(tris))
    a, da = tris[i, alone], d[i, alone]
    return np.stack([a + (tris[i, j] - a) * (da / (da - d[i, j]))[:, None] for j in ((alone + 1) % 3, (alone + 2) % 3)], 1)


def _middle_of(q, w, at) -> np.ndarray | None:
    """The middle of the circle that most of some places in a plane lie on, whatever else is there, a handle; None where `at` is not about as far from it, within a wall's thickness."""
    some = np.random.default_rng(0).integers(len(q), size=(400, 3))
    o, p, k = q[some[:, 0]], q[some[:, 1]] - q[some[:, 0]], q[some[:, 2]] - q[some[:, 0]]
    turn, a, b = 2 * (p[:, 0] * k[:, 1] - p[:, 1] * k[:, 0]), (p * p).sum(1), (k * k).sum(1)
    fine = np.abs(turn) > 1e-2 * np.sqrt(a * b)
    o, p, k, a, b, turn = (v[fine] for v in (o, p, k, a, b, turn))
    c = np.stack([a * k[:, 1] - b * p[:, 1], b * p[:, 0] - a * k[:, 0]], 1) / turn[:, None]
    r, c = np.linalg.norm(c, axis=1), c + o
    if not len(c):
        return None
    on = np.maximum(1 - np.abs(np.linalg.norm(q[None] - c[:, None], axis=2) / r[:, None] - 1) / .03, 0.0) @ w * (r < .6 * np.ptp(q, 0).max())  # a flat side is no part of a wide one
    c, r = c[on.argmax()], r[on.argmax()]
    return c if abs(np.linalg.norm(at - c) / r - 1) < .15 else None


def top_under(tris, places, under: float) -> float | None:
    """How high the highest of what lies below `under` is, at any of these places, `(x, y)`; None where nothing is there."""
    places = np.asarray(places, float)
    low, high = places.min(0), places.max(0)
    T = tris[(tris[..., :2].max(1) >= low).all(1) & (tris[..., :2].min(1) <= high).all(1) & (tris[..., 2].min(1) <= under)]
    a, u, v = T[:, 0], T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]
    det = u[:, 0] * v[:, 1] - u[:, 1] * v[:, 0]
    flat = np.abs(det) > 1e-14
    a, u, v, det = a[flat], u[flat], v[flat], det[flat]
    best = None
    for p in places:
        q = p - a[:, :2]
        s, r = (q[:, 0] * v[:, 1] - q[:, 1] * v[:, 0]) / det, (u[:, 0] * q[:, 1] - u[:, 1] * q[:, 0]) / det
        z = (a[:, 2] + s * u[:, 2] + r * v[:, 2])[(s >= -1e-9) & (r >= -1e-9) & (s + r <= 1 + 1e-9)]
        z = z[z <= under]
        if len(z) and (best is None or z.max() > best):
            best = float(z.max())
    return best


def farthest(tris, at, way) -> float | None:
    """How far from a place, that way, the last of some triangles is on the line through it, None where none is; less than 0 is on the other side."""
    a, u, v = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
    p = np.cross(way, v)
    det = (u * p).sum(1)
    on = np.abs(det) > 1e-14
    a, u, v, p, det = a[on], u[on], v[on], p[on], det[on]
    s = np.asarray(at, float) - a
    x, q = (s * p).sum(1) / det, np.cross(s, u)
    y, far = q @ way / det, (v * q).sum(1) / det
    far = far[(x >= -1e-3) & (y >= -1e-3) & (x + y <= 1 + 1e-3)]  # a seam has no gap
    return float(far.max()) if len(far) else None


def of_bones(chains) -> np.ndarray:
    """The triangles of tubes round chains of places, `[(k x 3, how thick)]`, closed at their ends: a hand by its bones."""
    out, a = [], np.linspace(0, 2 * np.pi, 9)
    for p, r in chains:
        for u, v in zip(p, p[1:]):
            if not (long := np.linalg.norm(v - u)) > 1e-9:
                continue
            w = (v - u) / long
            x = np.cross(w, np.eye(3)[np.abs(w).argmin()])
            x = x / np.linalg.norm(x)
            ring = r * (np.cos(a)[:, None] * x + np.sin(a)[:, None] * np.cross(w, x))
            s, e = u + ring, v + ring
            first, last = np.broadcast_to(u - .7 * r * w, s[1:].shape), np.broadcast_to(v + .7 * r * w, s[1:].shape)
            out += [np.stack(t, 1) for t in ((s[:-1], s[1:], e[1:]), (s[:-1], e[1:], e[:-1]), (s[1:], s[:-1], first), (e[:-1], e[1:], last))]
    return np.concatenate(out)


def of_box(half) -> np.ndarray:
    """The triangles of a body squared off a little, of what has a size and no skin that is known."""
    u, v = np.meshgrid(np.linspace(-np.pi / 2, np.pi / 2, 17), np.linspace(-np.pi, np.pi, 33), indexing="ij")
    way = np.stack([np.cos(u) * np.cos(v), np.cos(u) * np.sin(v), np.sin(u)], -1)
    P = way / ((np.abs(way) ** 3).sum(-1, keepdims=True) ** (1 / 3)) * np.maximum(np.asarray(half, float), 1e-5)
    a, b, c, d = P[:-1, :-1], P[1:, :-1], P[1:, 1:], P[:-1, 1:]
    tris = np.concatenate([np.stack([a, d, c], -2).reshape(-1, 3, 3), np.stack([a, c, b], -2).reshape(-1, 3, 3)])
    return tris[np.linalg.norm(np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]), axis=1) > 1e-16]


def nearest(tris, place) -> np.ndarray:
    """The nearest place of each triangle to one."""
    corners = (tris - place).transpose(1, 0, 2)
    a, b, c = corners
    n = np.cross(b - a, c - a)
    wide = (n * n).sum(1)
    flat = n * ((a * n).sum(1) / np.maximum(wide, 1e-30))[:, None]  # laid on its plane, if that is within it; else on one of its edges
    sides = [(corners[k], corners[(k + 1) % 3] - corners[k]) for k in range(3)]
    within = np.all([(np.cross(d, flat - p) * n).sum(1) >= 0 for p, d in sides], 0) & (wide > 1e-30)
    at = np.stack([flat, *(p + d * np.clip(-(p * d).sum(1) / np.maximum((d * d).sum(1), 1e-30), 0.0, 1.0)[:, None] for p, d in sides)])
    far = (at * at).sum(2)
    far[0] = np.where(within, far[0], np.inf)
    return at[far.argmin(0), np.arange(len(tris))] + place


#: The most triangles that the copies of one thing (`P.Copies`) are looked at in: a wood, a lawn, is nobody's to go round.
COPIES = 400_000


def _in_copies(node, top) -> list:
    """What a node is a copied thing of, the innermost first: `[(the node of the copies, which of their children it is in)]`, up to `top`."""
    from palladion.core.tables import Copies

    out = []
    while node is not top and node.parent is not None:
        if isinstance(node.parent, Copies):
            out.append((node.parent, node))
        node = node.parent
    return out


def of_one(h, seen=None, threads=False) -> np.ndarray | None:
    """The triangles in the scene of one member of a thing, as this line of the script has it, and not of those in it."""
    from palladion.core.nodes import Surface
    from palladion.core.tables import Copies
    from palladion.mobject.membership import scene_affine
    from palladion.rig.reads import now
    from palladion.three_d.copies import stand

    from .made import _nodes, _placed, _threads, _world

    seen, got, copies = set() if seen is None else seen, [], {}
    if h.node is not None and _in_copies(h.node, None):
        return None  # it is drawn where its copies are, which are of what copies it
    try:
        for n in _nodes(h.node) if h.node is not None else ():
            if isinstance(n, Surface) and id(n) not in seen:
                seen.add(id(n))
                copied = _in_copies(n, h.node)
                try:  # copies that go by the time are nowhere, and what stands beside them is where it is
                    stands = [stand(node, node.children.index(child) if len(node.children) > 1 else None) for node, child in copied]
                except TypeError:
                    continue
                P, _, tris, _ = _placed(n, copied[0][1] if copied else h.node)
                if copied:
                    copies.setdefault(id(copied[-1][0]), []).append((P[tris], copied, stands))
                else:
                    got.append(P[tris])
        for those in copies.values():
            if sum(len(many) * math.prod(len(M) for M, _ in stands) for many, _, stands in those) > COPIES:
                continue
            for many, copied, stands in those:
                for k, ((node, _), (M, at)) in enumerate(zip(copied, stands)):
                    many = (np.einsum("nij,tkj->ntki", M, many) + at[:, None, None]).reshape(-1, 3, 3)
                    A = _world(node, copied[k + 1][1] if k + 1 < len(copied) else h.node)
                    many = many @ A[:3, :3].T + A[:3, 3]
                if len(many):
                    got.append(many)
        above = scene_affine(h) if got or threads else None
        if threads and not isinstance(h.node, Copies):
            got += [P[tris] for P, _, tris, _ in _threads(h, above is None)]
        if not got:
            return None
        got = np.concatenate(got)
        if above is not None:
            A, b = (now(np.ravel(v).tolist(), "where a thing is") for v in above)
            got = got @ np.reshape(A, (3, 3)).T + b
        return np.asarray(got, float)
    except (TypeError, ValueError, NotImplementedError):  # a shape that goes by the time
        return None


def of(thing) -> np.ndarray | None:
    """The triangles of a thing in the scene, where this line of the script has it, in a hand too, and of what is drawn of lines thin rods along them;
    None of what has none."""
    from palladion.rig.reads import _script

    state, seen = _script(), set()
    got = [t for h in (thing if state is None else state.state(thing)).get_family() if (t := of_one(h, seen, threads=True)) is not None]
    return np.concatenate(got) if got else None
