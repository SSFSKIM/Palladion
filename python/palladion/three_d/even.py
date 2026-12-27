"""A mesh made anew of triangles that are all about as large, for what is worked out on it: a small triangle asks for short steps, and a long
one folds along itself. `even(points, faces, spacing)` keeps the shape, its rims, and the lines that are named; every new point says where on the old
triangles it lies, so that whatever they have (a rig's hold, a picture's coordinates) goes over."""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

_LONG, _SHORT = 4 / 3, 4 / 5  # of the spacing: what is split and what is drawn together
_STEP, _NONE = .5, .3


@dataclass
class Even:
    points: np.ndarray  # n x 3
    faces: np.ndarray  # m x 3
    on: np.ndarray  # of each point, the old triangle it lies on
    share: np.ndarray  # and how much of each of its three corners it is
    piece: np.ndarray  # of each new triangle, which piece it is of, where the lines cut the old ones apart
    old_piece: np.ndarray  # of each old one


def edges_of(faces: np.ndarray, n: int) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The edges, two points each, ascending; of each corner of each triangle the edge to the next; and how many triangles each has."""
    a, b = faces, np.roll(faces, -1, 1)
    key = np.minimum(a, b).astype(np.int64) * n + np.maximum(a, b)
    keys, of, count = np.unique(key, return_inverse=True, return_counts=True)
    return np.stack([keys // n, keys % n], 1), of.reshape(-1, 3), count


def pieces(faces: np.ndarray, of: np.ndarray, cut: np.ndarray) -> np.ndarray:
    """Which triangles hang together, over edges that aren't `cut`."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    m = len(faces)
    e, f = of.reshape(-1), np.repeat(np.arange(m), 3)
    keep = ~cut[e]
    e, f = e[keep], f[keep]
    order = np.argsort(e, kind="stable")
    e, f = e[order], f[order]
    same = np.flatnonzero(e[1:] == e[:-1])
    return connected_components(coo_matrix((np.ones(len(same)), (f[same], f[same + 1])), (m, m)), directed=False)[1]


def parted(points: np.ndarray, faces: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Which of the points each of the new ones is, and the triangles: the same skin where no edge has more than two triangles, and those turn one way, as a cloth's have to: of several walls that meet
    in one edge the two that go on most smoothly stay together, and the others get points of their own there."""
    N = _unit(_across(points, faces))

    def meet(F, n):
        """Of each edge that is not as it should be the triangles' sides there, those that stay together before the others; and the sides of the sound ones, two each."""
        _, of, count = edges_of(F, n)
        up = (F < np.roll(F, -1, 1)).reshape(-1)
        order = np.argsort(of.reshape(-1), kind="stable")
        begin = np.append(0, np.cumsum(count))
        two = begin[:-1][count == 2]
        sound = up[order[two]] != up[order[two + 1]]
        odd = []
        for e in np.sort(np.concatenate([np.flatnonzero(count > 2), np.flatnonzero(count == 2)[~sound]])):
            h = order[begin[e]:begin[e + 1]]
            i, j = np.triu_indices(len(h), 1)
            how = (N[h[i] // 3] * N[h[j] // 3]).sum(1) - 4 * (up[h[i]] == up[h[j]])
            best = np.argmax(how)
            stay = (i[best], j[best]) if how[best] > -2 else (0,)
            odd.append((h[list(stay)], np.delete(h, stay)))
        return np.stack([order[two[sound]], order[two[sound] + 1]], 1), odd

    links, odd = meet(faces, len(points))
    if not odd:
        return np.arange(len(points)), faces
    links = np.concatenate([links, *(stay[None] for stay, _ in odd if len(stay) == 2)])
    a, b = links.T
    # The corners of the triangles, each with those at the same point that lie across an edge that stays.
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    ends = lambda h: (h, h // 3 * 3 + (h % 3 + 1) % 3)  # noqa: E731
    (a0, a1), (b0, b1) = ends(a), ends(b)
    flat = faces.reshape(-1)
    same = flat[a0] == flat[b0]
    x, y = np.concatenate([a0, a1]), np.concatenate([np.where(same, b0, b1), np.where(same, b1, b0)])
    _, whose = connected_components(coo_matrix((np.ones(len(x)), (x, y)), (len(flat), len(flat))), directed=False)
    _, first, new = np.unique(whose, return_index=True, return_inverse=True)
    at, F = flat[first], new.reshape(-1, 3)
    # Walls that also hang together round both ends of the edge still share it: of all but those that stay the triangle there lets go of one of its ends.
    while (odd := meet(F, len(at))[1]):
        flat = F.reshape(-1).copy()
        for _, others in odd:
            for k in others:
                at = np.append(at, at[flat[k]])
                flat[k] = len(at) - 1
        F = flat.reshape(-1, 3)
    return at, F


def turned_against(faces: np.ndarray, n: int) -> np.ndarray:
    """Which triangles to turn over for all that hang together to face one way: the fewer of them. None of a sheet that has but one side."""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    _, of, count = edges_of(faces, n)
    up, m = (faces < np.roll(faces, -1, 1)).reshape(-1), len(faces)
    order = np.argsort(of.reshape(-1), kind="stable")
    two = np.append(0, np.cumsum(count))[:-1][count == 2]
    a, b = order[two], order[two + 1]
    if (up[a] != up[b]).all():
        return np.zeros(m, bool)
    f, g, other = a // 3, b // 3, m * (up[a] == up[b])  # each triangle twice, as it is and turned over
    k, whose = connected_components(coo_matrix((np.ones(2 * len(f)), (np.concatenate([f, f + m]), np.concatenate([g + other, g + m - other]))), (2 * m, 2 * m)), directed=False)
    as_is = np.bincount(whose[:m], minlength=k)
    return (whose[:m] != whose[m:]) & (as_is[whose[m:]] > as_is[whose[:m]])


def _unit(v: np.ndarray) -> np.ndarray:
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-300)


def _across(P: np.ndarray, F: np.ndarray) -> np.ndarray:
    return np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])


def nearest_on(p: np.ndarray, a: np.ndarray, b: np.ndarray, c: np.ndarray) -> np.ndarray:
    """The shares of a triangle's corners at its place nearest to p, for as many as there are."""
    ab, ac, ap = b - a, c - a, p - a
    dot = lambda x, y: (x * y).sum(-1)  # noqa: E731
    d1, d2, bp, cp = dot(ab, ap), dot(ac, ap), p - b, p - c
    d3, d4, d5, d6 = dot(ab, bp), dot(ac, bp), dot(ab, cp), dot(ac, cp)
    va, vb, vc = d3 * d6 - d5 * d4, d5 * d2 - d1 * d6, d1 * d4 - d3 * d2
    over = lambda x, y: x / np.where(np.abs(y) > 1e-300, y, 1.)  # noqa: E731
    total = va + vb + vc
    v, w = over(vb, total), over(vc, total)
    out = np.stack([1 - v - w, v, w], -1)

    def put(when, *shares):
        out[when] = np.stack(np.broadcast_arrays(*shares), -1)[when]

    t = over(d4 - d3, (d4 - d3) + (d5 - d6))
    put((va <= 0) & (d4 - d3 >= 0) & (d5 - d6 >= 0), 0 * t, 1 - t, t)
    t = over(d2, d2 - d6)
    put((vb <= 0) & (d2 >= 0) & (d6 <= 0), 1 - t, 0 * t, t)
    t = over(d1, d1 - d3)
    put((vc <= 0) & (d1 >= 0) & (d3 <= 0), 1 - t, t, 0 * t)
    put((d6 >= 0) & (d5 <= d6), 0 * t, 0 * t, 0 * t + 1)
    put((d3 >= 0) & (d4 <= d3), 0 * t, 0 * t + 1, 0 * t)
    put((d1 <= 0) & (d2 <= 0), 0 * t + 1, 0 * t, 0 * t)
    return out


class Onto:
    """The place on some triangles nearest to a point."""

    def __init__(self, P: np.ndarray, F: np.ndarray, fine: float):
        from scipy.spatial import cKDTree

        self.P, self.F = P, F
        a, b, c = P[F[:, 0]], P[F[:, 1]], P[F[:, 2]]
        long = np.sqrt(np.maximum.reduce([((x - y) ** 2).sum(1) for x, y in ((a, b), (b, c), (c, a))]))
        n = np.clip(np.ceil(long / fine).astype(int), 1, 64)
        places, whose = [], []
        for k in np.unique(n):
            i, j = np.divmod(np.arange((k + 1) ** 2), k + 1)
            u, v = (i + 1 / 3) / k, (j + 1 / 3) / k
            keep = u + v <= 1.0001
            u, v = u[keep][:, None], v[keep][:, None]
            at = np.flatnonzero(n == k)
            places.append((a[at][:, None] * (1 - u - v) + b[at][:, None] * u + c[at][:, None] * v).reshape(-1, 3))
            whose.append(np.repeat(at, len(u)))
        self.whose, self.tree = np.concatenate(whose), cKDTree(np.concatenate(places))

    def __call__(self, p: np.ndarray, way: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray]:
        """The triangles and the shares of their corners. `way`: how the surface faces at each point; triangles that face the other way, the
        far side of a thin thing, are not taken."""
        k = min(12, len(self.whose))
        near = self.whose[self.tree.query(p, k, workers=4)[1].reshape(len(p), k)]
        q = self.P[self.F[near]]
        share = nearest_on(p[:, None], q[..., 0, :], q[..., 1, :], q[..., 2, :])
        off = (((share[..., None] * q).sum(2) - p[:, None]) ** 2).sum(-1)
        if way is not None:
            faces = np.cross(q[..., 1, :] - q[..., 0, :], q[..., 2, :] - q[..., 0, :])
            off = off + 1e6 * ((faces * way[:, None]).sum(-1) < 0)
        best = off.argmin(1)
        rows = np.arange(len(p))
        return near[rows, best], share[rows, best]


def even(points: np.ndarray, faces: np.ndarray, spacing: float, lines: np.ndarray | None = None, rounds: int = 6) -> Even:
    """`lines`: edges of the old mesh, two points each, that stay: the borders of a picture's coordinates, of colours. Rims stay by themselves."""
    P0, F0 = np.asarray(points, float), np.asarray(faces, np.int64)
    over = turned_against(F0, len(P0))
    F0 = np.where(over[:, None], F0[:, [0, 2, 1]], F0)
    if lines is None:  # which are named by their points
        apart, F0 = parted(P0, F0)
        P0 = P0[apart]
    n0 = len(P0)
    E, of, count = edges_of(F0, n0)
    cut = count != 2
    if lines is not None and len(lines):
        lo, hi = np.sort(np.asarray(lines, np.int64), 1).T
        cut |= np.isin(E[:, 0] * n0 + E[:, 1], lo * n0 + hi)
    old_piece = pieces(F0, of, cut)
    used, F = np.unique(F0, return_inverse=True)
    P, F, piece = P0[used].copy(), F.reshape(-1, 3), old_piece.copy()
    back = np.empty(n0, np.int64)
    back[used] = np.arange(len(used))
    L = back[E[cut]]  # the lines, as edges of what there is
    onto = Onto(P0, F0, .5 * spacing)
    old = P0[E[cut]]

    def along(p: np.ndarray) -> np.ndarray:
        """The places on the old lines nearest to some points."""
        from scipy.spatial import cKDTree

        a, way = old[:, 0], old[:, 1] - old[:, 0]
        n = np.clip(np.ceil(np.linalg.norm(way, axis=1) / (.25 * spacing)).astype(int), 1, 256)
        whose = np.repeat(np.arange(len(old)), n)
        t = (np.arange(len(whose)) - np.repeat(np.append(0, np.cumsum(n)[:-1]), n) + .5) / n[whose]
        near = whose[cKDTree(a[whose] + t[:, None] * way[whose]).query(p, min(4, len(whose)))[1].reshape(len(p), -1)]
        t = np.clip(((p[:, None] - a[near]) * way[near]).sum(-1) / np.maximum((way[near] ** 2).sum(-1), 1e-300), 0, 1)
        q = a[near] + t[..., None] * way[near]
        return q[np.arange(len(p)), ((q - p[:, None]) ** 2).sum(-1).argmin(1)]

    def table():
        n = len(P)
        E, of, count = edges_of(F, n)
        line = np.isin(E[:, 0] * n + E[:, 1], np.minimum(L[:, 0], L[:, 1]) * n + np.maximum(L[:, 0], L[:, 1])) if len(L) else np.zeros(len(E), bool)
        long = np.linalg.norm(P[E[:, 0]] - P[E[:, 1]], axis=1)
        return E, of, count, line, long

    def stays() -> np.ndarray:
        """Points where lines turn, 1, and where they end or meet, 2."""
        n = len(P)
        many = np.bincount(L.reshape(-1), minlength=n) if len(L) else np.zeros(n, int)
        out = 2 * ((many != 2) & (many > 0))
        if len(L):
            way = _unit(P[L[:, 1]] - P[L[:, 0]])
            total = np.zeros((n, 3))
            np.add.at(total, L[:, 0], way), np.add.at(total, L[:, 1], -way)
            out += (many == 2) & (np.linalg.norm(total, axis=1) > .8)  # by more than some 45 degrees
        return out

    def split() -> bool:
        nonlocal P, F, piece, L
        E, of, _, line, long = table()
        if not (long > _LONG * spacing).any():
            return False
        worst = np.where(long[of] > _LONG * spacing, long[of] + 1e-12 * of, -1.)
        mine = of[np.arange(len(F)), worst.argmax(1)]
        wants = worst.max(1) > 0
        asked = np.bincount(mine[wants], minlength=len(E))
        chosen = (asked == np.bincount(of.reshape(-1), minlength=len(E))) & (asked > 0)
        if not chosen.any():
            return False
        new = np.full(len(E), -1)
        new[chosen] = len(P) + np.arange(chosen.sum())
        P = np.concatenate([P, P[E[chosen]].mean(1)])
        f, j = np.nonzero(chosen[of])  # at most one a triangle, as each asked for one
        a, b, c = F[f, j], F[f, (j + 1) % 3], F[f, (j + 2) % 3]
        m = new[of[f, j]]
        F = F.copy()
        F[f] = np.stack([a, m, c], 1)
        F, piece = np.concatenate([F, np.stack([m, b, c], 1)]), np.concatenate([piece, piece[f]])
        both = chosen & line
        if both.any():
            n = len(P)
            gone = np.isin(np.minimum(L[:, 0], L[:, 1]) * n + np.maximum(L[:, 0], L[:, 1]), E[both, 0] * n + E[both, 1])
            L = np.concatenate([L[~gone], np.stack([E[both, 0], new[both]], 1), np.stack([new[both], E[both, 1]], 1)])
        return True

    def needles() -> np.ndarray:
        """Triangles that are hardly any higher than nothing."""
        long = np.linalg.norm(P[F] - P[np.roll(F, 1, 1)], axis=2).max(1)
        return np.linalg.norm(_across(P, F), axis=1) < _NONE * spacing * long

    def shave() -> bool:
        """Takes away needles that lie along a rim with their longest side."""
        nonlocal F, piece, L
        E, of, count, line, long = table()
        side = long[of].argmax(1)
        rows = np.arange(len(F))
        on = np.zeros(len(P), bool)
        on[L.reshape(-1)] = True
        go = needles() & (count[of[rows, side]] == 1) & ~on[F[rows, (side + 2) % 3]]
        tip, first = F[rows, (side + 2) % 3], np.full(len(P), len(F))
        np.minimum.at(first, tip[go], rows[go])
        go &= first[tip] == rows
        if not go.any():
            return False
        a, b, c = F[go, side[go]], F[go, (side[go] + 1) % 3], tip[go]
        n = len(P)
        gone = np.isin(np.minimum(L[:, 0], L[:, 1]) * n + np.maximum(L[:, 0], L[:, 1]), np.minimum(a, b) * n + np.maximum(a, b))
        L = np.concatenate([L[~gone], np.stack([a, c], 1), np.stack([c, b], 1)])
        F, piece = F[~go], piece[~go]
        return True

    def draw_together(rng) -> bool:
        nonlocal P, F, piece, L
        E, of, count, line, long = table()
        n = len(P)
        on = np.zeros(n, int)
        on[L.reshape(-1)] = 1
        on += stays()
        a, b = E.T
        # Which end stays: that on a line, else the first; both on lines only along one.
        flip = on[b] > on[a]
        keep, gone = np.where(flip, b, a), np.where(flip, a, b)
        may = (long < _SHORT * spacing) & (on[gone] < 2) & ((on[gone] == 0) | line)
        may |= (long < _STEP * spacing) & (on[gone] == 2) & line  # a turn within less than that is a step of the line that was cut, no corner
        may |= long < _NONE * spacing
        if not may.any():
            return False
        near = [np.concatenate([a, b]), np.concatenate([b, a])]
        ways = np.bincount(near[0], minlength=n)
        start = np.append(0, np.cumsum(ways))
        ring = near[1][np.argsort(near[0], kind="stable")]
        rank = np.where(may, rng.permutation(len(E)) + 1, len(E) + 9)
        first = np.full(n, len(E) + 9)
        np.minimum.at(first, a, rank), np.minimum.at(first, b, rank)
        around = first.copy()
        np.minimum.at(around, near[0], first[near[1]])
        go = np.flatnonzero(may & (rank == around[a]) & (rank == around[b]))
        # What both know may be no more than the corners of the triangles at the edge.
        x, y = keep[go], gone[go]
        whose = np.repeat(np.arange(len(go)), ways[x])
        at = np.arange(len(whose)) - np.repeat(np.append(0, np.cumsum(ways[x])[:-1]), ways[x]) + start[x][whose]
        p, q = ring[at], y[whose]
        key = np.minimum(p, q) * n + np.maximum(p, q)
        keys = a * n + b
        known = keys[np.minimum(np.searchsorted(keys, key), len(keys) - 1)] == key
        go = go[np.bincount(whose[known], minlength=len(go)) == count[go]]
        if not len(go):
            return False
        to = np.arange(n)
        Q = P.copy()
        middle = (on[keep[go]] == 0) & (on[gone[go]] == 0)
        Q[keep[go[middle]]] = (P[a[go[middle]]] + P[b[go[middle]]]) / 2
        to[gone[go]] = keep[go]
        G = to[F]
        whole = (G[:, 0] != G[:, 1]) & (G[:, 1] != G[:, 2]) & (G[:, 2] != G[:, 0])
        before, after = _across(P, F), _across(Q, G)
        long = lambda P, F: np.linalg.norm(P[F] - P[np.roll(F, 1, 1)], axis=2).max(1)  # noqa: E731
        # How a needle lies says nothing: what it turns to doesn't matter.
        bad = (before * after).sum(1) < .2 * np.linalg.norm(before, axis=1) * np.linalg.norm(after, axis=1)
        bad |= long(Q, G) > np.maximum(_LONG * spacing, 1.001 * long(P, F))  # nor may it make what would only be split again
        bad &= whole & ~needles()
        if bad.any():  # what would turn a triangle over isn't done
            wrong = np.zeros(n, bool)
            wrong[F[bad].reshape(-1)] = True
            again = ~(wrong[keep[go]] | wrong[gone[go]])
            if not again.any():
                return False
            go, middle = go[again], middle[again]
            to, Q = np.arange(n), P.copy()
            Q[keep[go[middle]]] = (P[a[go[middle]]] + P[b[go[middle]]]) / 2
            to[gone[go]] = keep[go]
            G = to[F]
            whole = (G[:, 0] != G[:, 1]) & (G[:, 1] != G[:, 2]) & (G[:, 2] != G[:, 0])
        P, F, piece = Q, G[whole], piece[whole]
        if len(L):
            L = np.sort(to[L], 1)
            L = np.unique(L[L[:, 0] != L[:, 1]], axis=0)
        used = np.unique(F)
        number = np.full(n, -1)
        number[used] = np.arange(len(used))
        P, F = P[used], number[F]
        L = number[L]
        L = L[(L >= 0).all(1)]
        return True

    def turn(rng) -> bool:
        """Edges whose two triangles are better the other way across (Delaunay)."""
        nonlocal F
        E, of, count, line, _ = table()
        n = len(P)
        e = of.reshape(-1)
        order = np.argsort(e, kind="stable")
        begin = np.append(0, np.cumsum(count))[:-1]
        two = np.flatnonzero((count == 2) & ~line)
        s0, s1 = order[begin[two]], order[begin[two] + 1]
        f0, j0, f1, j1 = s0 // 3, s0 % 3, s1 // 3, s1 % 3
        a, b, c, d = F[f0, j0], F[f0, (j0 + 1) % 3], F[f0, (j0 + 2) % 3], F[f1, (j1 + 2) % 3]
        right = (F[f1, j1] == b) & (c != d)
        cos = lambda o, p, q: (_unit(P[p] - P[o]) * _unit(P[q] - P[o])).sum(1)  # noqa: E731
        angle = np.arccos(np.clip(cos(c, a, b), -1, 1)) + np.arccos(np.clip(cos(d, a, b), -1, 1))
        N = _across(P, F)
        thin = needles()
        flat = ((_unit(N[f0]) * _unit(N[f1])).sum(1) > .8) | thin[f0] | thin[f1]
        there = np.isin(np.minimum(c, d) * n + np.maximum(c, d), E[:, 0] * n + E[:, 1])
        one, other = _across(P, np.stack([a, d, c], 1)), _across(P, np.stack([d, b, c], 1))
        both = N[f0] + N[f1]
        sound = ((one * both).sum(1) > 0) & ((other * both).sum(1) > 0)
        may = np.flatnonzero(right & flat & sound & ~there & (angle > np.pi + 1e-3))
        if not len(may):
            return False
        rank = rng.permutation(len(may))
        first = np.full(len(F), len(may))
        np.minimum.at(first, f0[may], rank), np.minimum.at(first, f1[may], rank)
        go = may[(rank == first[f0[may]]) & (rank == first[f1[may]])]
        lo, hi = np.minimum(c[go], d[go]), np.maximum(c[go], d[go])
        go = go[np.unique(lo * n + hi, return_index=True)[1]]
        F = F.copy()
        F[f0[go]], F[f1[go]] = np.stack([a[go], d[go], c[go]], 1), np.stack([d[go], b[go], c[go]], 1)
        return True

    def spread() -> None:
        """Each point toward the middle of its neighbours, on the old surface; on a line along it."""
        nonlocal P
        E, _, _, _, _ = table()
        n = len(P)
        fixed = stays() > 0
        lined = np.zeros(n, bool)
        lined[L.reshape(-1)] = True

        def middle(E):
            total, many = np.zeros((n, 3)), np.bincount(E.reshape(-1), minlength=n)
            np.add.at(total, E[:, 0], P[E[:, 1]]), np.add.at(total, E[:, 1], P[E[:, 0]])
            return total / np.maximum(many, 1)[:, None]

        N = np.zeros((n, 3))
        across = _across(P, F)
        for k in range(3):
            np.add.at(N, F[:, k], across)
        N = _unit(N)
        to = middle(E) - P
        to -= (to * N).sum(1, keepdims=True) * N
        Q = P + .8 * to
        if len(L):
            Q[lined] = (P + .5 * (middle(L) - P))[lined]
        Q[fixed] = P[fixed]
        free = np.flatnonzero(~lined)
        f, share = onto(Q[free], N[free])
        Q[free] = (share[..., None] * P0[F0[f]]).sum(1)
        at_line = np.flatnonzero(lined & ~fixed)
        if len(at_line):
            Q[at_line] = along(Q[at_line])
        P = Q

    rng = np.random.default_rng(5)
    for _ in range(40):
        if not split():
            break
    for _ in range(rounds):
        for step in (lambda: draw_together(rng), split, lambda: turn(rng)):
            for _ in range(12):
                if not step():
                    break
        spread()
    for _ in range(4):  # what the last spreading has drawn out
        if not split():
            break
    for _ in range(6):
        if not turn(rng):
            break
    for _ in range(24):  # what the last steps have left of needles
        if not needles().any() or not any([draw_together(rng), turn(rng), shave()]):
            break

    sound = np.linalg.norm(_across(P, F), axis=1) > 1e-3 * spacing**2  # what is as good as a line weighs nothing
    used, F = np.unique(F[sound], return_inverse=True)
    P, F, piece = P[used], F.reshape(-1, 3), piece[sound]
    apart, F = parted(P, F)  # nor have those that were made more than two at an edge
    P = P[apart]
    N = np.zeros_like(P)
    across = _across(P, F)
    for k in range(3):
        np.add.at(N, F[:, k], across)
    on, share = onto(P, _unit(N))
    points = (share[..., None] * P0[F0[on]]).sum(1)
    return Even(points, F, on, np.where(over[on][:, None], share[:, [0, 2, 1]], share), piece, old_piece)


def welded(points: np.ndarray, faces: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The same with one point where several lie in one place, as a picture's border gives them twice; and which of the triangles are left."""
    fine = 1e-6 * max(float(np.ptp(points, axis=0).max()), 1e-300)
    _, first, one = np.unique(np.round(points / fine).astype(np.int64), axis=0, return_index=True, return_inverse=True)
    F = one.reshape(-1)[faces]
    keep = np.flatnonzero((F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 2] != F[:, 0]))
    keep = keep[np.sort(np.unique(np.sort(F[keep], 1), axis=0, return_index=True)[1])]
    return points[first], F[keep], keep


def sewn_up(points: np.ndarray, faces: np.ndarray) -> np.ndarray:
    """The same triangles as one sheet where two rims lie on each other all along an edge: a point that is there twice, for a picture's border or for a
    crease that is shaded sharp, is one. What only touches, or lies on something of its own, stays two."""
    fine = 1e-6 * max(float(np.ptp(points[faces], axis=(0, 1)).max(initial=0)), 1e-300)
    place = np.unique(np.round(points / fine).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1)
    n = len(points)
    a, b = faces.reshape(-1).astype(np.int64), np.roll(faces, -1, 1).reshape(-1).astype(np.int64)
    key = np.minimum(a, b) * n + np.maximum(a, b)
    _, of, count = np.unique(key, return_inverse=True, return_counts=True)
    a, b = (x[count[of.reshape(-1)] == 1] for x in (a, b))
    lo, hi = np.minimum(place[a], place[b]), np.maximum(place[a], place[b])
    order = np.argsort(lo * n + hi, kind="stable")
    key = (lo * n + hi)[order]
    begin = np.flatnonzero(np.append(True, key[1:] != key[:-1])) if len(key) else np.zeros(0, int)
    pair = begin[np.diff(np.append(begin, len(key))) == 2]
    x, y = order[pair], order[pair + 1]
    good = (place[a[x]] == place[b[y]]) & (lo[x] != hi[x])  # they go along it opposite ways, as the two sides of a sheet do
    x, y = x[good], y[good]
    if not len(x):
        return faces
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    i, j = np.concatenate([a[x], b[x]]), np.concatenate([b[y], a[y]])
    whose = connected_components(coo_matrix((np.ones(len(i)), (i, j)), (n, n)), directed=False)[1]
    first = np.full(whose.max() + 1, n)
    np.minimum.at(first, whose, np.arange(n))
    return first[whose][faces]


# What a triangle becomes where its first edge, its first two or all three are halved: of each new corner how much it is of the old three.
_A, _B, _C = np.eye(3)
_HALVED = {1: ((_A, (_A + _B) / 2, _C), ((_A + _B) / 2, _B, _C)),
           2: (((_A + _B) / 2, _B, (_B + _C) / 2), (_A, (_A + _B) / 2, (_B + _C) / 2), (_A, (_B + _C) / 2, _C)),
           3: ((_A, (_A + _B) / 2, (_C + _A) / 2), ((_A + _B) / 2, _B, (_B + _C) / 2), ((_C + _A) / 2, (_B + _C) / 2, _C), ((_A + _B) / 2, (_B + _C) / 2, (_C + _A) / 2))}


def finer(points: np.ndarray, faces: np.ndarray, corners: np.ndarray, long: float, stay: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The same shape with its edges halved until none is longer than `long`; `corners`, m x 3 x k, goes over as it is on the flat triangles. Triangles
    whose points are all of `stay` are left as they are: where nothing moves, more points would show the triangles' own flatness."""
    stay = np.zeros(len(points), bool) if stay is None else stay
    P, F, U = points, faces, corners
    while True:
        E, of, _ = edges_of(F, len(P))
        halve = np.linalg.norm(P[E[:, 0]] - P[E[:, 1]], axis=1) > long
        moves = np.zeros(len(E), bool)
        moves[of[~stay[F].all(1)]] = True
        halve &= moves
        if not halve.any():
            return P, F, U
        middle = np.full(len(E), -1)
        middle[halve] = len(P) + np.arange(int(halve.sum()))
        P, stay = np.concatenate([P, P[E[halve]].mean(1)]), np.append(stay, stay[E[halve]].all(1))
        marks = halve[of]
        many = marks.sum(1)
        turn = np.where(many == 1, marks.argmax(1), np.where(many == 2, ((~marks).argmax(1) + 1) % 3, 0))
        at = (np.arange(3) + turn[:, None]) % 3
        rows = np.arange(len(F))[:, None]
        F, U, mid = F[rows, at], U[rows, at], middle[of][rows, at]
        new, over = [F[many == 0]], [U[many == 0]]
        for n, parts in _HALVED.items():
            mine = many == n
            for part in parts:
                share = np.stack(part)
                new.append(np.stack([F[mine, w.argmax()] if w.max() == 1 else mid[mine, {(0, 1): 0, (1, 2): 1, (0, 2): 2}[tuple(np.flatnonzero(w))]] for w in part], 1))
                over.append(np.einsum("ck,mkx->mcx", share, U[mine]))
        F, U = np.concatenate(new), np.concatenate(over)


def stands_over(P: np.ndarray, F: np.ndarray, points: np.ndarray, way: np.ndarray, fine: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Of each of some points that lie about a surface the three of its own that it goes with, and how much of the second and the third of them it is and
    how high it stands, along the ways that the surface faces at each of the three (cpp/sim/src/cloth/worn.cpp). `way`: how what the points are of faces
    there; 0: it doesn't matter. Last how far beside its place each comes to stand so, as one does that lies far from all of them."""
    N, across = np.zeros_like(P), _across(P, F)
    for k in range(3):
        np.add.at(N, F[:, k], across)
    N = _unit(N)
    T = F[Onto(P, F, fine)(points, way)[0]]
    high = np.zeros(len(points))
    for _ in range(12):  # in the plane that lies so high
        a, b, c = (P[T[:, k]] + high[:, None] * N[T[:, k]] for k in range(3))
        n = _unit(np.cross(b - a, c - a))
        off = ((points - a) * n).sum(1)
        high += np.clip(off, -.01, .01)
    a, b, c = (P[T[:, k]] + high[:, None] * N[T[:, k]] for k in range(3))
    p, u, v = points - a, b - a, c - a
    uu, uv, vv, pu, pv = (u * u).sum(1), (u * v).sum(1), (v * v).sum(1), (p * u).sum(1), (p * v).sum(1)
    det = np.maximum(uu * vv - uv * uv, 1e-300)
    share = np.stack([np.clip((vv * pu - uv * pv) / det, -.5, 1.5), np.clip((uu * pv - uv * pu) / det, -.5, 1.5)], 1)
    return T, np.concatenate([share, high[:, None]], 1), np.linalg.norm(a + share[:, :1] * u + share[:, 1:] * v - points, axis=1)


def laid_flat(points: np.ndarray, faces: np.ndarray, warp: np.ndarray) -> np.ndarray:
    """Each triangle by itself in a plane, m x 3 x 2: the first number along `warp`, a direction for each of them in space, the second across it."""
    a, b, c = (points[faces[:, k]] for k in range(3))
    n = _unit(np.cross(b - a, c - a))
    along = warp - (warp * n).sum(1, keepdims=True) * n
    poor = np.linalg.norm(along, axis=1) < 1e-6 * np.maximum(np.linalg.norm(warp, axis=1), 1e-300)
    along[poor] = (b - a)[poor]
    along = _unit(along)
    side = np.cross(n, along)
    return np.stack([np.stack([((p - a) * along).sum(1), ((p - a) * side).sum(1)], 1) for p in (a, b, c)], 1)
